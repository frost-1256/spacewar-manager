// SPDX-License-Identifier: MIT
//
// Windows 11 cellular modem query and Dual-SIM slot switching via the pure WinRT C++ ABI
// (windows.networking.networkoperators.h + dynamic LoadLibraryW on api-ms-win-core-winrt-*.dll).
// Zero third-party deps, zero extra link libraries, and strictly no PII (no IMEI/IMSI/ICCID/MSISDN).
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winsvc.h>
#include <hstring.h>
#include <windows.networking.connectivity.h>
#include <windows.networking.networkoperators.h>
#include <wrl/client.h>
#include <optional>
#include <string>

namespace epi {
namespace sys {

enum class SimSlotState { Unknown, Empty, Ready, Active, Error };
enum class RegState { None, Deregistered, Searching, Home, Roaming, Partner, Denied };
enum class SimSwitchResult { None, Ok, Unsupported, Denied, Busy, Failed };

struct SimSwitchOutcome {
    SimSwitchResult Result = SimSwitchResult::None;
    int TargetSlot = -1;
    HRESULT Hr = S_OK;
    int ModemStatus = 0; // ABI MobileBroadbandModemStatus
};

struct CellularInfo {
    bool Known = false;
    bool Present = false;
    int SlotCount = 0;
    int CurrentSlot = -1;                   // 0=SIM 1, 1=SIM 2, -1=unknown
    SimSlotState SlotStates[2] = {SimSlotState::Unknown, SimSlotState::Unknown};
    std::wstring ProviderName;              // e.g. "SoftBank", "KDDI" (no PII)
    std::wstring ProviderId;                // MCC/MNC e.g. "44020" (no PII)
    RegState Registration = RegState::None;
    std::wstring DataClass;                 // "LTE", "5G NSA", "5G SA", "UMTS", etc.
    std::optional<int> SignalPercent;       // 0..100 when available from signal bars
    bool SlotSwitchingSupported = false;
    std::optional<DWORD> ModemServiceState; // SERVICE_* for SpacewarModem
};

// Pure mapping helpers (directly testable on hosts without a modem).
inline SimSlotState MapSlotState(int state)
{
    namespace NO = ABI::Windows::Networking::NetworkOperators;
    switch (state) {
    case NO::MobileBroadbandSlotState_Active:
    case NO::MobileBroadbandSlotState_ActiveEsim:
        return SimSlotState::Active;
    case NO::MobileBroadbandSlotState_Off:
    case NO::MobileBroadbandSlotState_NotReady:
        return SimSlotState::Ready;
    case NO::MobileBroadbandSlotState_Empty:
    case NO::MobileBroadbandSlotState_OffEmpty:
    case NO::MobileBroadbandSlotState_ActiveEsimNoProfile:
        return SimSlotState::Empty;
    case NO::MobileBroadbandSlotState_Error:
        return SimSlotState::Error;
    default:
        return SimSlotState::Unknown;
    }
}

inline RegState MapRegState(int state)
{
    namespace NO = ABI::Windows::Networking::NetworkOperators;
    switch (state) {
    case NO::NetworkRegistrationState_Deregistered: return RegState::Deregistered;
    case NO::NetworkRegistrationState_Searching:    return RegState::Searching;
    case NO::NetworkRegistrationState_Home:         return RegState::Home;
    case NO::NetworkRegistrationState_Roaming:      return RegState::Roaming;
    case NO::NetworkRegistrationState_Partner:      return RegState::Partner;
    case NO::NetworkRegistrationState_Denied:       return RegState::Denied;
    default:                                        return RegState::None;
    }
}

inline std::wstring MapDataClass(unsigned int bits, const std::wstring& custom = {})
{
    namespace NO = ABI::Windows::Networking::NetworkOperators;
    if ((bits & NO::DataClasses_NewRadioStandalone) != 0)    return L"5G SA";
    if ((bits & NO::DataClasses_NewRadioNonStandalone) != 0) return L"5G NSA";
    if ((bits & NO::DataClasses_LteAdvanced) != 0)           return L"LTE";
    if ((bits & (NO::DataClasses_Hsdpa | NO::DataClasses_Hsupa)) == (NO::DataClasses_Hsdpa | NO::DataClasses_Hsupa)) return L"HSPA";
    if ((bits & NO::DataClasses_Hsdpa) != 0)                 return L"HSDPA";
    if ((bits & NO::DataClasses_Hsupa) != 0)                 return L"HSUPA";
    if ((bits & NO::DataClasses_Umts) != 0)                  return L"UMTS";
    if ((bits & NO::DataClasses_Edge) != 0)                  return L"EDGE";
    if ((bits & NO::DataClasses_Gprs) != 0)                  return L"GPRS";
    if ((bits & (NO::DataClasses_Cdma1xRtt | NO::DataClasses_Cdma1xEvdo | NO::DataClasses_Cdma1xEvdoRevA |
                 NO::DataClasses_Cdma1xEvdv | NO::DataClasses_Cdma3xRtt | NO::DataClasses_Cdma1xEvdoRevB |
                 NO::DataClasses_CdmaUmb)) != 0)             return L"CDMA";
    if ((bits & NO::DataClasses_Custom) != 0 && !custom.empty()) return custom;
    return {};
}

inline std::optional<int> MapSignalBarsToPercent(int bars)
{
    if (bars < 0 || bars > 5) return {};
    return bars * 20;
}

inline SimSwitchResult MapSwitchStatus(HRESULT hr, int modemStatus)
{
    namespace NO = ABI::Windows::Networking::NetworkOperators;
    if (hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)) return SimSwitchResult::Denied;
    if (hr == REGDB_E_CLASSNOTREG || hr == E_NOTIMPL || hr == E_NOINTERFACE || hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED))
        return SimSwitchResult::Unsupported;
    if (FAILED(hr)) return SimSwitchResult::Failed;
    switch (modemStatus) {
    case NO::MobileBroadbandModemStatus_Success:         return SimSwitchResult::Ok;
    case NO::MobileBroadbandModemStatus_Busy:            return SimSwitchResult::Busy;
    case NO::MobileBroadbandModemStatus_NoDeviceSupport: return SimSwitchResult::Unsupported;
    default:                                             return SimSwitchResult::Failed;
    }
}

inline bool CanSwitchSimSlot(const CellularInfo& info, int slotIndex, bool switching)
{
    return info.Present && info.SlotSwitchingSupported && info.SlotCount >= 2 &&
           slotIndex >= 0 && slotIndex < 2 && slotIndex != info.CurrentSlot &&
           info.SlotStates[slotIndex] != SimSlotState::Empty && !switching;
}

namespace cellular_detail {

using RoInitializeFn = HRESULT(WINAPI*)(int);
using RoUninitializeFn = void(WINAPI*)();
using RoGetActivationFactoryFn = HRESULT(WINAPI*)(HSTRING, REFIID, void**);
using WinCreateStrRefFn = HRESULT(WINAPI*)(PCWSTR, UINT32, HSTRING_HEADER*, HSTRING*);
using WinGetStrRawBufFn = PCWSTR(WINAPI*)(HSTRING, UINT32*);
using WinDeleteStrFn = HRESULT(WINAPI*)(HSTRING);

struct WinRtApi {
    HMODULE Core = nullptr;
    HMODULE Str = nullptr;
    RoInitializeFn RoInit = nullptr;
    RoUninitializeFn RoUninit = nullptr;
    RoGetActivationFactoryFn RoGetFactory = nullptr;
    WinCreateStrRefFn CreateStrRef = nullptr;
    WinGetStrRawBufFn GetStrRawBuf = nullptr;
    WinDeleteStrFn DeleteStr = nullptr;

    bool Ready() const
    {
        return RoInit && RoUninit && RoGetFactory && CreateStrRef && GetStrRawBuf && DeleteStr;
    }
};

inline const WinRtApi& GetWinRtApi()
{
    static const WinRtApi api = [] {
        WinRtApi a;
        a.Core = LoadLibraryW(L"api-ms-win-core-winrt-l1-1-0.dll");
        a.Str = LoadLibraryW(L"api-ms-win-core-winrt-string-l1-1-0.dll");
        if (a.Core) {
            a.RoInit = reinterpret_cast<RoInitializeFn>(reinterpret_cast<void*>(GetProcAddress(a.Core, "RoInitialize")));
            a.RoUninit = reinterpret_cast<RoUninitializeFn>(reinterpret_cast<void*>(GetProcAddress(a.Core, "RoUninitialize")));
            a.RoGetFactory = reinterpret_cast<RoGetActivationFactoryFn>(reinterpret_cast<void*>(GetProcAddress(a.Core, "RoGetActivationFactory")));
        }
        if (a.Str) {
            a.CreateStrRef = reinterpret_cast<WinCreateStrRefFn>(reinterpret_cast<void*>(GetProcAddress(a.Str, "WindowsCreateStringReference")));
            a.GetStrRawBuf = reinterpret_cast<WinGetStrRawBufFn>(reinterpret_cast<void*>(GetProcAddress(a.Str, "WindowsGetStringRawBuffer")));
            a.DeleteStr = reinterpret_cast<WinDeleteStrFn>(reinterpret_cast<void*>(GetProcAddress(a.Str, "WindowsDeleteString")));
        }
        return a;
    }();
    return api;
}

class RoScope {
public:
    explicit RoScope(const WinRtApi& api) : api_(api)
    {
        if (!api_.Ready()) return;
        const HRESULT hr = api_.RoInit(1 /* RO_INIT_MULTITHREADED */);
        if (SUCCEEDED(hr)) { uninit_ = true; ok_ = true; }
        else if (hr == RPC_E_CHANGED_MODE) { ok_ = true; }
    }
    ~RoScope() { if (uninit_) api_.RoUninit(); }
    RoScope(const RoScope&) = delete;
    RoScope& operator=(const RoScope&) = delete;
    bool Ok() const { return ok_; }

private:
    const WinRtApi& api_;
    bool ok_ = false;
    bool uninit_ = false;
};

class OwnedHString {
public:
    explicit OwnedHString(const WinRtApi& api) : api_(api) {}
    ~OwnedHString() { Reset(); }
    OwnedHString(const OwnedHString&) = delete;
    OwnedHString& operator=(const OwnedHString&) = delete;
    HSTRING* Put() { Reset(); return &str_; }
    void Reset() { if (str_) { (void)api_.DeleteStr(str_); str_ = nullptr; } }
    std::wstring ToString() const
    {
        if (!str_) return {};
        UINT32 len = 0;
        const PCWSTR raw = api_.GetStrRawBuf(str_, &len);
        return (raw && len > 0) ? std::wstring(raw, len) : std::wstring();
    }

private:
    const WinRtApi& api_;
    HSTRING str_ = nullptr;
};

inline std::optional<DWORD> ReadModemServiceState()
{
    const SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return {};
    const SC_HANDLE service = OpenServiceW(scm, L"SpacewarModem", SERVICE_QUERY_STATUS);
    std::optional<DWORD> state;
    if (service) {
        SERVICE_STATUS status = {};
        if (QueryServiceStatus(service, &status)) state = status.dwCurrentState;
        CloseServiceHandle(service);
    }
    CloseServiceHandle(scm);
    return state;
}

template <class T>
inline HRESULT GetDefaultModem(const WinRtApi& api, T** outModem)
{
    namespace NO = ABI::Windows::Networking::NetworkOperators;
    *outModem = nullptr;
    HSTRING_HEADER header = {};
    HSTRING classId = nullptr;
    const wchar_t* name = RuntimeClass_Windows_Networking_NetworkOperators_MobileBroadbandModem;
    const HRESULT hrStr = api.CreateStrRef(name, static_cast<UINT32>(wcslen(name)), &header, &classId);
    if (FAILED(hrStr)) return hrStr;
    Microsoft::WRL::ComPtr<NO::IMobileBroadbandModemStatics> statics;
    const HRESULT hrFac = api.RoGetFactory(classId, __uuidof(NO::IMobileBroadbandModemStatics), reinterpret_cast<void**>(statics.GetAddressOf()));
    if (FAILED(hrFac) || !statics) return FAILED(hrFac) ? hrFac : E_NOINTERFACE;
    return statics->GetDefault(outModem);
}

inline std::optional<int> ReadSignalPercent(ABI::Windows::Networking::NetworkOperators::IMobileBroadbandNetwork* network)
{
    namespace NC = ABI::Windows::Networking::Connectivity;
    if (!network) return {};
    Microsoft::WRL::ComPtr<NC::INetworkAdapter> adapter;
    if (FAILED(network->get_NetworkAdapter(adapter.GetAddressOf())) || !adapter) return {};
    Microsoft::WRL::ComPtr<__FIAsyncOperation_1_Windows__CNetworking__CConnectivity__CConnectionProfile> op;
    if (FAILED(adapter->GetConnectedProfileAsync(op.GetAddressOf())) || !op) return {};
    Microsoft::WRL::ComPtr<IAsyncInfo> info;
    if (FAILED(op.As(&info)) || !info) return {};
    AsyncStatus status = AsyncStatus::Started;
    for (int i = 0; i < 30; ++i) {
        if (FAILED(info->get_Status(&status))) return {};
        if (status != AsyncStatus::Started) break;
        Sleep(10);
    }
    if (status != AsyncStatus::Completed) {
        (void)info->Cancel();
        return {};
    }
    Microsoft::WRL::ComPtr<NC::IConnectionProfile> profile;
    if (FAILED(op->GetResults(profile.GetAddressOf())) || !profile) return {};
    Microsoft::WRL::ComPtr<NC::IConnectionProfile2> profile2;
    if (FAILED(profile.As(&profile2)) || !profile2) return {};
    Microsoft::WRL::ComPtr<__FIReference_1_byte> barsRef;
    if (FAILED(profile2->GetSignalBars(barsRef.GetAddressOf())) || !barsRef) return {};
    BYTE bars = 0;
    if (FAILED(barsRef->get_Value(&bars))) return {};
    return MapSignalBarsToPercent(bars);
}

} // namespace cellular_detail

// Reads cellular status and Dual-SIM slot states. Safe to call on a background worker thread.
inline CellularInfo QueryCellular()
{
    namespace NO = ABI::Windows::Networking::NetworkOperators;
    CellularInfo out;
    out.Known = true;
    out.ModemServiceState = cellular_detail::ReadModemServiceState();

    const cellular_detail::WinRtApi& api = cellular_detail::GetWinRtApi();
    if (!api.Ready()) return out;
    const cellular_detail::RoScope ro(api);
    if (!ro.Ok()) return out;

    Microsoft::WRL::ComPtr<NO::IMobileBroadbandModem> modem;
    if (FAILED(cellular_detail::GetDefaultModem(api, modem.GetAddressOf())) || !modem) return out;
    out.Present = true;

    std::wstring customClass;
    Microsoft::WRL::ComPtr<NO::IMobileBroadbandDeviceInformation> devInfo;
    if (SUCCEEDED(modem->get_DeviceInformation(devInfo.GetAddressOf())) && devInfo) {
        // Strictly omit IMEI / IMSI / ICCID / MSISDN / DeviceId getters.
        cellular_detail::OwnedHString custom(api);
        if (SUCCEEDED(devInfo->get_CustomDataClass(custom.Put()))) customClass = custom.ToString();

        Microsoft::WRL::ComPtr<NO::IMobileBroadbandDeviceInformation4> devInfo4;
        if (SUCCEEDED(devInfo.As(&devInfo4)) && devInfo4) {
            Microsoft::WRL::ComPtr<NO::IMobileBroadbandSlotManager> slotMgr;
            if (SUCCEEDED(devInfo4->get_SlotManager(slotMgr.GetAddressOf())) && slotMgr) {
                out.SlotSwitchingSupported = true;
                INT32 current = -1;
                if (SUCCEEDED(slotMgr->get_CurrentSlotIndex(&current)) && current >= 0) out.CurrentSlot = current;
                Microsoft::WRL::ComPtr<__FIVectorView_1_Windows__CNetworking__CNetworkOperators__CMobileBroadbandSlotInfo> infos;
                if (SUCCEEDED(slotMgr->get_SlotInfos(infos.GetAddressOf())) && infos) {
                    UINT32 count = 0;
                    if (SUCCEEDED(infos->get_Size(&count))) {
                        out.SlotCount = static_cast<int>(count);
                        for (UINT32 i = 0; i < count; ++i) {
                            Microsoft::WRL::ComPtr<NO::IMobileBroadbandSlotInfo> slot;
                            if (FAILED(infos->GetAt(i, slot.GetAddressOf())) || !slot) continue;
                            INT32 idx = -1;
                            NO::MobileBroadbandSlotState st = NO::MobileBroadbandSlotState_Unknown;
                            if (SUCCEEDED(slot->get_Index(&idx)) && idx >= 0 && idx < 2 && SUCCEEDED(slot->get_State(&st)))
                                out.SlotStates[idx] = MapSlotState(static_cast<int>(st));
                        }
                    }
                }
            }
        }
    }

    Microsoft::WRL::ComPtr<NO::IMobileBroadbandNetwork> network;
    if (SUCCEEDED(modem->get_CurrentNetwork(network.GetAddressOf())) && network) {
        NO::NetworkRegistrationState reg = NO::NetworkRegistrationState_None;
        if (SUCCEEDED(network->get_NetworkRegistrationState(&reg))) out.Registration = MapRegState(static_cast<int>(reg));
        cellular_detail::OwnedHString provName(api), provId(api);
        if (SUCCEEDED(network->get_RegisteredProviderName(provName.Put()))) out.ProviderName = provName.ToString();
        if (SUCCEEDED(network->get_RegisteredProviderId(provId.Put()))) out.ProviderId = provId.ToString();
        NO::DataClasses dc = NO::DataClasses_None;
        if (SUCCEEDED(network->get_RegisteredDataClass(&dc))) out.DataClass = MapDataClass(static_cast<unsigned int>(dc), customClass);
        out.SignalPercent = cellular_detail::ReadSignalPercent(network.Get());
    }
    return out;
}

// Calls IMobileBroadbandSlotManager::SetCurrentSlot(slotIndex, &status). Always run on a worker thread.
inline SimSwitchOutcome SwitchSimSlot(int slotIndex)
{
    namespace NO = ABI::Windows::Networking::NetworkOperators;
    if (slotIndex < 0 || slotIndex >= 2) return {SimSwitchResult::Unsupported, slotIndex, E_INVALIDARG, 0};

    const cellular_detail::WinRtApi& api = cellular_detail::GetWinRtApi();
    if (!api.Ready()) return {SimSwitchResult::Unsupported, slotIndex, E_NOTIMPL, 0};
    const cellular_detail::RoScope ro(api);
    if (!ro.Ok()) return {SimSwitchResult::Failed, slotIndex, CO_E_NOTINITIALIZED, 0};

    Microsoft::WRL::ComPtr<NO::IMobileBroadbandModem> modem;
    const HRESULT hrModem = cellular_detail::GetDefaultModem(api, modem.GetAddressOf());
    if (FAILED(hrModem)) return {MapSwitchStatus(hrModem, 0), slotIndex, hrModem, 0};
    if (!modem) return {SimSwitchResult::Unsupported, slotIndex, HRESULT_FROM_WIN32(ERROR_NOT_FOUND), 0};

    Microsoft::WRL::ComPtr<NO::IMobileBroadbandDeviceInformation> devInfo;
    const HRESULT hrDev = modem->get_DeviceInformation(devInfo.GetAddressOf());
    if (FAILED(hrDev) || !devInfo) return {MapSwitchStatus(FAILED(hrDev) ? hrDev : E_NOINTERFACE, 0), slotIndex, hrDev, 0};

    Microsoft::WRL::ComPtr<NO::IMobileBroadbandDeviceInformation4> devInfo4;
    const HRESULT hr4 = devInfo.As(&devInfo4);
    if (FAILED(hr4) || !devInfo4) return {SimSwitchResult::Unsupported, slotIndex, hr4, 0};

    Microsoft::WRL::ComPtr<NO::IMobileBroadbandSlotManager> slotMgr;
    const HRESULT hrMgr = devInfo4->get_SlotManager(slotMgr.GetAddressOf());
    if (FAILED(hrMgr) || !slotMgr) return {SimSwitchResult::Unsupported, slotIndex, FAILED(hrMgr) ? hrMgr : E_NOINTERFACE, 0};

    Microsoft::WRL::ComPtr<__FIVectorView_1_Windows__CNetworking__CNetworkOperators__CMobileBroadbandSlotInfo> infos;
    if (SUCCEEDED(slotMgr->get_SlotInfos(infos.GetAddressOf())) && infos) {
        UINT32 count = 0;
        if (SUCCEEDED(infos->get_Size(&count)) && static_cast<UINT32>(slotIndex) >= count)
            return {SimSwitchResult::Unsupported, slotIndex, E_INVALIDARG, 0};
    }

    NO::MobileBroadbandModemStatus status = NO::MobileBroadbandModemStatus_OtherFailure;
    const HRESULT hr = slotMgr->SetCurrentSlot(static_cast<INT32>(slotIndex), &status);
    return {MapSwitchStatus(hr, static_cast<int>(status)), slotIndex, hr, static_cast<int>(status)};
}

} // namespace sys
} // namespace epi
