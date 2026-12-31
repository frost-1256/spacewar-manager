// SPDX-License-Identifier: MIT
//
// Which drivers are installed, and how Windows sees them: by hardware ID, because the number of a
// root-enumerated device differs from phone to phone. Only reads.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <initguid.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <ks.h>
#include <ksmedia.h>
#include <algorithm>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

namespace epi {
namespace sys {

enum class Health { Absent, Online, Disabled, Fault };
enum DeviceIndex { kDevPort, kDevPmic, kDevGlyph, kDevHaptics, kDevFlash, kDevCamera, kDevCameraDiag, kDevSensorRpc, kDevSensors, kDevAudio, kDevGpu,
                   kDevFingerprint, kDevQupI2c, kDevQupI2cSpb, kDevQupUart, kDevQupGpi, kDevQupSpi,
                   kDevIpa, kDevMbb, kDevRmtfsMem,
                   kDevTouch, kDevWifi, kDevBluetooth, kDevAdsp, kDevices };
struct DeviceId { const wchar_t* Name; const wchar_t* Hardware[2]; const wchar_t* Service; };    // Service: another way to find it, or null
inline constexpr DeviceId kIds[] = {
    {L"EpiPort", {L"ROOT\\EPIPORT", nullptr}, nullptr},
    {L"EpiPmicGlink", {L"ACPI\\QCOM0A8E", L"ACPI\\VEN_QCOM&DEV_0A8E"}, nullptr},
    {L"EpiGlyph", {L"ROOT\\EPIGLYPH", L"ACPI\\AKAT0003"}, nullptr},
    {L"EpiHaptics", {L"ROOT\\EPIHAPTICS", nullptr}, nullptr},
    {L"EpiFlash", {L"ROOT\\EPIFLASH", nullptr}, nullptr},
    {L"EpiCamAvs", {L"ROOT\\EPICAMAVS", nullptr}, nullptr},
    {L"EpiCam", {L"ROOT\\EPICAM", nullptr}, nullptr},
    {L"EpiSensorRpc", {L"ROOT\\EPISENSORRPC", nullptr}, nullptr},
    {L"EpiSensors", {L"ROOT\\EPISENSORS", nullptr}, nullptr},
    {L"EpiAudio", {L"ROOT\\EPIAUDIO", L"ACPI\\AKAT0002"}, L"EpiAudio"},
    {L"Epinephrine Adreno 642L", {L"ACPI\\AKAT0001", L"ACPI\\VEN_AKAT&DEV_0001"}, nullptr},
    {L"SpacewarFpWbdi", {L"ROOT\\SPACEWARFPWBDI", nullptr}, L"SpacewarFpWbdi"},
    {L"EpiI2c", {L"ROOT\\EPII2C", nullptr}, L"EpiI2c"},
    {L"EpiI2cSpb", {nullptr, nullptr}, L"EpiI2cSpb"},
    {L"EpiUart", {nullptr, nullptr}, L"EpiUart"},
    {L"EpiGpi", {nullptr, nullptr}, L"EpiGpi"},
    {L"EpiSpi", {nullptr, nullptr}, L"EpiSpi"},
    {L"EpiIpa", {L"ACPI\\QCOM0A6A", nullptr}, L"EpiIpa"},
    {L"EpiMbb", {L"ROOT\\EPIMBB", L"IPAB\\EPIMBB"}, L"EpiMbb"},
    {L"EpiRmtfsMem", {L"ROOT\\EPIRMTFSMEM", nullptr}, L"EpiRmtfsMem"},
    {L"Touch FT3680", {L"ACPI\\FTSX3680", L"ACPI\\VEN_FTSX&DEV_3680"}, nullptr},
    {L"Wi-Fi WCN6750", {L"WPSS\\VEN_QCOM&DEV_0A28", nullptr}, nullptr},
    {L"Bluetooth", {L"ACPI\\QCOM0A6B", L"ACPI\\VEN_QCOM&DEV_0A6B"}, nullptr},
    {L"ADSP", {L"ACPI\\QCOM0A1B", L"ACPI\\VEN_QCOM&DEV_0A1B"}, nullptr}};
static_assert(std::size(kIds) == kDevices, "names");

struct DeviceInfo {
    Health State = Health::Absent;
    ULONG Problem = 0;                          // CM_PROB_*
    std::wstring Instance, Version, Name, Service;
};

// The whole ID, or its beginning up to a part like &SUBSYS or an instance: ROOT\EPICAM is not ROOT\EPICAMAVS.
inline bool IsId(const wchar_t* text, const DeviceId& id)
{
    const size_t length = wcslen(text);
    for (const wchar_t* wanted : id.Hardware) {
        const size_t part = wanted ? wcslen(wanted) : 0;
        if (part == 0 || length < part || (text[part] != 0 && text[part] != L'&' && text[part] != L'\\')) continue;
        if (CompareStringOrdinal(text, static_cast<int>(part), wanted, static_cast<int>(part), TRUE) == CSTR_EQUAL) return true;
    }
    return false;
}
// list: a REG_MULTI_SZ
inline bool HasId(const wchar_t* list, const DeviceId& id)
{
    for (; *list; list += wcslen(list) + 1) if (IsId(list, id)) return true;
    return false;
}
inline Health HealthOf(bool present, ULONG status, ULONG problem)
{
    if (!present) return Health::Absent;
    if ((status & DN_HAS_PROBLEM) != 0) return problem == CM_PROB_DISABLED ? Health::Disabled : Health::Fault;
    return (status & DN_STARTED) != 0 ? Health::Online : Health::Fault;
}
inline int HealthRank(Health h)
{
    switch (h) {
    case Health::Online: return 3;
    case Health::Fault: return 2;
    case Health::Disabled: return 1;
    default: return 0;
    }
}
inline bool BetterHealth(Health current, Health candidate) { return HealthRank(candidate) > HealthRank(current); }

enum class Lens { Front, Wide, Ultrawide, Count };
constexpr int kLenses = static_cast<int>(Lens::Count);
struct LensId { const wchar_t* English; const wchar_t* Japanese; const wchar_t* Reference; };
inline constexpr LensId kLensIds[kLenses] = {
    {L"Front 16 MP", L"フロント 16 MP", L"{5E771AA0-8779-4B82-B9ED-5120841014E7}"},
    {L"Rear Wide 50 MP QSC", L"背面 広角 50 MP QSC", L"{5E771AA1-8779-4B82-B9ED-5120841014E7}"},
    {L"Rear Ultrawide 50 MP", L"背面 超広角 50 MP", L"{5E771AA2-8779-4B82-B9ED-5120841014E7}"}};
inline bool HasReference(const std::vector<wchar_t>& list, const wchar_t* reference)
{
    for (const wchar_t* p = list.data(); !list.empty() && *p; p += wcslen(p) + 1) {
        const std::wstring path = p;
        const size_t length = wcslen(reference);
        if (path.size() >= length && CompareStringOrdinal(path.c_str() + path.size() - length, -1, reference, -1, TRUE) == CSTR_EQUAL) return true;
    }
    return false;
}

struct DeviceScan {
    DeviceInfo Devices[kDevices];
    Health Lenses[kLenses] = {};
    // Both drive the same camera hardware.
    bool CameraConflict() const { return Devices[kDevCamera].State == Health::Online && Devices[kDevCameraDiag].State == Health::Online; }
};

namespace detail {
inline std::wstring Text(HDEVINFO set, SP_DEVINFO_DATA* device, const DEVPROPKEY& key)
{
    wchar_t text[256] = {};
    DEVPROPTYPE type = 0;
    return SetupDiGetDevicePropertyW(set, device, &key, &type, reinterpret_cast<BYTE*>(text), sizeof(text) - sizeof(wchar_t), nullptr, 0) && type == DEVPROP_TYPE_STRING ? text : L"";
}
inline std::vector<wchar_t> Interfaces(const std::wstring& instance, ULONG flags)
{
    GUID category = KSCATEGORY_VIDEO_CAMERA;
    ULONG size = 0;
    std::wstring id = instance;
    if (CM_Get_Device_Interface_List_SizeW(&size, &category, id.data(), flags) != CR_SUCCESS || size == 0) return {};
    std::vector<wchar_t> list(size + 1);
    if (CM_Get_Device_Interface_ListW(&category, id.data(), list.data(), size, flags) != CR_SUCCESS) return {};
    return list;
}
}

inline DeviceScan ScanDevices()
{
    DeviceScan out;
    const HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES);     // also those that are not there now
    if (set == INVALID_HANDLE_VALUE) return out;
    SP_DEVINFO_DATA device = {};
    device.cbSize = sizeof(device);
    std::vector<wchar_t> ids(2048);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &device); ++i) {
        std::fill(ids.begin(), ids.end(), L'\0');
        wchar_t instance[MAX_DEVICE_ID_LEN] = {}, service[64] = {};
        (void)SetupDiGetDeviceInstanceIdW(set, &device, instance, static_cast<DWORD>(std::size(instance)), nullptr);
        (void)SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_SERVICE, nullptr, reinterpret_cast<BYTE*>(service), sizeof(service) - sizeof(wchar_t), nullptr);
        if (!SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_HARDWAREID, nullptr, reinterpret_cast<BYTE*>(ids.data()), static_cast<DWORD>((ids.size() - 2) * sizeof(wchar_t)), nullptr)) ids[0] = 0;
        for (int d = 0; d < kDevices; ++d) {
            const bool same = HasId(ids.data(), kIds[d]) || IsId(instance, kIds[d]) || (kIds[d].Service && CompareStringOrdinal(service, -1, kIds[d].Service, -1, TRUE) == CSTR_EQUAL);
            if (!same) continue;
            ULONG status = 0, problem = 0;
            const bool present = CM_Get_DevNode_Status(&status, &problem, device.DevInst, 0) == CR_SUCCESS;
            const Health health = HealthOf(present, status, problem);
            DeviceInfo& info = out.Devices[d];
            // Prefer Online over Fault over Disabled over Absent regardless of enumeration order.
            if (!BetterHealth(info.State, health)) continue;
            info.State = health;
            info.Problem = problem;
            info.Instance = instance;
            info.Service = service;
            info.Version = detail::Text(set, &device, DEVPKEY_Device_DriverVersion);
            info.Name = detail::Text(set, &device, DEVPKEY_Device_DeviceDesc);
        }
    }
    SetupDiDestroyDeviceInfoList(set);

    const DeviceInfo& camera = out.Devices[kDevCamera];
    if (camera.State == Health::Absent) return out;
    const std::vector<wchar_t> active = detail::Interfaces(camera.Instance, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    const std::vector<wchar_t> all = detail::Interfaces(camera.Instance, CM_GET_DEVICE_INTERFACE_LIST_ALL_DEVICES);
    for (int i = 0; i < kLenses; ++i)
        out.Lenses[i] = HasReference(active, kLensIds[i].Reference) ? Health::Online : camera.State != Health::Online ? camera.State : HasReference(all, kLensIds[i].Reference) ? Health::Disabled : Health::Absent;
    return out;
}

} // namespace sys
} // namespace epi
