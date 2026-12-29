// SPDX-License-Identifier: MIT
//
// How Windows itself is set up, for the diagnostics page: test signing, the desktop window manager, and
// the registry values that spacewar-doctor.ps1 checks as well. Reads only, except ResetAndStartSensorRpc().
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../ioctl/layout.hxx"
#include <winsvc.h>
#include <winternl.h>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace epi {
namespace sys {

enum class GuardActionResult { None, Ok, RegistryFailed, OpenFailed, StartFailed, Cancelled, ElevationFailed };
struct GuardOutcome {
    GuardActionResult Result = GuardActionResult::None;
    DWORD Error = ERROR_SUCCESS;
};

inline constexpr DWORD kGuardExitTagShift = 24;
inline constexpr DWORD kGuardExitErrMask = 0x00FFFFFFu;

inline DWORD EncodeGuardExitCode(const GuardOutcome& o)
{
    switch (o.Result) {
    case GuardActionResult::Ok: return 0;
    case GuardActionResult::RegistryFailed: return (1u << kGuardExitTagShift) | (o.Error & kGuardExitErrMask);
    case GuardActionResult::OpenFailed: return (2u << kGuardExitTagShift) | (o.Error & kGuardExitErrMask);
    case GuardActionResult::StartFailed: return (3u << kGuardExitTagShift) | (o.Error & kGuardExitErrMask);
    default: return (4u << kGuardExitTagShift) | (o.Error & kGuardExitErrMask);
    }
}
inline GuardOutcome DecodeGuardExitCode(DWORD code)
{
    if (code == 0) return {GuardActionResult::Ok, ERROR_SUCCESS};
    const DWORD err = code & kGuardExitErrMask;
    switch (code >> kGuardExitTagShift) {
    case 1: return {GuardActionResult::RegistryFailed, err};
    case 2: return {GuardActionResult::OpenFailed, err};
    case 3: return {GuardActionResult::StartFailed, err};
    default: return {GuardActionResult::ElevationFailed, code};
    }
}

struct PlatformInfo {
    bool Known = false;
    int64_t At = 0;                             // seconds since 1970
    std::optional<bool> TestSigning;
    int DwmMb = -1;                             // working set, -1: not known
    std::optional<DWORD> AutoGuard, SleepStudyDisabled, HibernateEnabled, SlateMode, Qci2cStart;
    std::optional<DWORD> SensorRpcState;        // EPIRPC_STATE from \\.\EpiSensorRpc, empty if unavailable
    std::optional<DWORD> WbioSrvcState;
    std::optional<DWORD> FodOverlayState;
    std::optional<bool> FpEngineAdapter;
    std::optional<DWORD> QcTreeFsListener;
    uint64_t UptimeSeconds = 0;
    std::wstring Windows;                       // "10.0.26100.1234"
};

inline constexpr wchar_t kSensorParameters[] = L"SYSTEM\\CurrentControlSet\\Services\\EpiSensorRpc\\Parameters";

inline std::optional<DWORD> ReadNumber(const wchar_t* key, const wchar_t* value)
{
    DWORD data = 0, size = sizeof(data);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_DWORD, nullptr, &data, &size) != ERROR_SUCCESS) return {};
    return data;
}
inline std::optional<DWORD> ReadServiceState(const wchar_t* serviceName)
{
    const SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return {};
    const SC_HANDLE service = OpenServiceW(scm, serviceName, SERVICE_QUERY_STATUS);
    std::optional<DWORD> state;
    if (service) {
        SERVICE_STATUS status = {};
        if (QueryServiceStatus(service, &status)) state = status.dwCurrentState;
        CloseServiceHandle(service);
    }
    CloseServiceHandle(scm);
    return state;
}
inline bool FileExists(const std::wstring& path)
{
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}
inline bool SensorRpcStateActive(DWORD state)
{
    return state == EpiRpcWaitingFiles || state == EpiRpcWaitingChannel || state == EpiRpcAttaching || state == EpiRpcListening || state == EpiRpcRetrying;
}
// Read-only live query of \\.\EpiSensorRpc. Returns empty if absent, access-denied, or ABI mismatch.
inline std::optional<DWORD> ReadSensorRpcState()
{
    HANDLE device = CreateFileW(EPIRPC_WIN32_PATH, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (device == INVALID_HANDLE_VALUE) return {};
    EPIRPC_STATUS status = {};
    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(device, IOCTL_EPIRPC_STATUS, nullptr, 0, &status, sizeof(status), &returned, nullptr);
    CloseHandle(device);
    if (!ok || returned != sizeof(status) || status.Version != EPIRPC_VERSION) return {};
    return status.State;
}
// Needs administrator rights. Persists AutoGuard = 0 across reboots via RegFlushKey().
inline LSTATUS ClearSensorGuard()
{
    HKEY key = nullptr;
    LSTATUS status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kSensorParameters, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, &key);
    if (status != ERROR_SUCCESS) return status;
    const DWORD zero = 0;
    status = RegSetValueExW(key, L"AutoGuard", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&zero), sizeof(zero));
    if (status == ERROR_SUCCESS) status = RegFlushKey(key);
    RegCloseKey(key);
    return status;
}
// Clears AutoGuard (flushed) and sends IOCTL_EPIRPC_START so EpiSensorRpc attaches immediately without reboot.
inline GuardOutcome ResetAndStartSensorRpc()
{
    const LSTATUS regStatus = ClearSensorGuard();
    if (regStatus != ERROR_SUCCESS) return {GuardActionResult::RegistryFailed, static_cast<DWORD>(regStatus)};

    HANDLE device = CreateFileW(EPIRPC_WIN32_PATH, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (device == INVALID_HANDLE_VALUE) return {GuardActionResult::OpenFailed, GetLastError()};

    DWORD returned = 0;
    const BOOL started = DeviceIoControl(device, IOCTL_EPIRPC_START, nullptr, 0, nullptr, 0, &returned, nullptr);
    const DWORD startError = started ? ERROR_SUCCESS : GetLastError();
    if (!started) {
        EPIRPC_STATUS current = {};
        DWORD outBytes = 0;
        const bool alreadyActive = DeviceIoControl(device, IOCTL_EPIRPC_STATUS, nullptr, 0, &current, sizeof(current), &outBytes, nullptr) &&
                                   outBytes == sizeof(current) && current.Version == EPIRPC_VERSION && SensorRpcStateActive(current.State);
        CloseHandle(device);
        return alreadyActive ? GuardOutcome{GuardActionResult::Ok, ERROR_SUCCESS} : GuardOutcome{GuardActionResult::StartFailed, startError};
    }

    for (int i = 0; i < 8; ++i) {
        Sleep(100);
        EPIRPC_STATUS status = {};
        DWORD outBytes = 0;
        if (!DeviceIoControl(device, IOCTL_EPIRPC_STATUS, nullptr, 0, &status, sizeof(status), &outBytes, nullptr)) break;
        if (outBytes != sizeof(status) || status.Version != EPIRPC_VERSION) break;
        if (status.State != EpiRpcAutoBlocked && status.State != EpiRpcIdle &&
            (status.State == EpiRpcListening || status.State >= EpiRpcStopped)) break;
    }
    CloseHandle(device);
    return {GuardActionResult::Ok, ERROR_SUCCESS};
}

namespace detail {
using QuerySystem = NTSTATUS(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
inline QuerySystem SystemQuery()
{
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    return ntdll ? reinterpret_cast<QuerySystem>(reinterpret_cast<void*>(GetProcAddress(ntdll, "NtQuerySystemInformation"))) : nullptr;
}
inline constexpr ULONG kProcesses = 5, kCodeIntegrity = 103, kTestSign = 0x02;
}

inline std::optional<bool> ReadTestSigning()
{
    struct { ULONG Length, Options; } info = {sizeof(info), 0};
    const detail::QuerySystem query = detail::SystemQuery();
    if (!query || query(detail::kCodeIntegrity, &info, sizeof(info), nullptr) < 0) return {};
    return (info.Options & detail::kTestSign) != 0;
}
// dwm.exe runs as another user, so its handle is not for everybody. The list of all processes is.
inline int ReadDwmMb()
{
    const detail::QuerySystem query = detail::SystemQuery();
    DWORD session = 0;
    if (!query || !ProcessIdToSessionId(GetCurrentProcessId(), &session)) return -1;
    std::vector<ULONGLONG> buffer(128 * 1024);  // 1 MB
    ULONG needed = 0;
    NTSTATUS status = 0;
    for (int tries = 0; tries < 5; ++tries) {
        const ULONG size = static_cast<ULONG>(buffer.size() * sizeof(ULONGLONG));
        status = query(detail::kProcesses, buffer.data(), size, &needed);
        if (status >= 0) break;
        buffer.resize((static_cast<size_t>(std::max(needed, size)) + 256 * 1024) / sizeof(ULONGLONG));
    }
    if (status < 0) return -1;
    const BYTE* at = reinterpret_cast<const BYTE*>(buffer.data());
    for (;;) {
        const SYSTEM_PROCESS_INFORMATION& p = *reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(at);
        if (p.SessionId == session && p.ImageName.Buffer && CompareStringOrdinal(p.ImageName.Buffer, p.ImageName.Length / 2, L"dwm.exe", -1, TRUE) == CSTR_EQUAL)
            return static_cast<int>(p.WorkingSetSize / (1024 * 1024));
        if (p.NextEntryOffset == 0) return -1;
        at += p.NextEntryOffset;
    }
}

inline PlatformInfo ReadPlatform(int64_t now)
{
    PlatformInfo out;
    out.Known = true;
    out.At = now;
    out.TestSigning = ReadTestSigning();
    out.DwmMb = ReadDwmMb();
    out.AutoGuard = ReadNumber(kSensorParameters, L"AutoGuard");
    out.SensorRpcState = ReadSensorRpcState();
    out.SleepStudyDisabled = ReadNumber(L"SYSTEM\\CurrentControlSet\\Control\\Power", L"SleepStudyDisabled");
    out.HibernateEnabled = ReadNumber(L"SYSTEM\\CurrentControlSet\\Control\\Power", L"HibernateEnabled");
    out.SlateMode = ReadNumber(L"SYSTEM\\CurrentControlSet\\Control\\PriorityControl", L"ConvertibleSlateMode");
    out.Qci2cStart = ReadNumber(L"SYSTEM\\CurrentControlSet\\Services\\qci2c", L"Start");
    out.WbioSrvcState = ReadServiceState(L"WbioSrvc");
    out.FodOverlayState = ReadServiceState(L"SpacewarFodOverlay");
    wchar_t sysDir[MAX_PATH] = {};
    const UINT sysLen = GetSystemDirectoryW(sysDir, static_cast<UINT>(std::size(sysDir)));
    if (sysLen > 0 && sysLen < std::size(sysDir))
        out.FpEngineAdapter = FileExists(std::wstring(sysDir, sysLen) + L"\\WinBioPlugIns\\SpacewarEngineAdapter.dll");
    out.QcTreeFsListener = ReadNumber(L"SYSTEM\\CurrentControlSet\\Services\\QcTrEE\\Parameters", L"FSListener");
    out.UptimeSeconds = GetTickCount64() / 1000;
    const wchar_t* const version = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    wchar_t build[32] = {};
    DWORD size = sizeof(build);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, version, L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, build, &size) == ERROR_SUCCESS)
        out.Windows = L"10.0." + std::wstring(build) + L"." + std::to_wstring(ReadNumber(version, L"UBR").value_or(0));
    return out;
}

} // namespace sys
} // namespace epi
