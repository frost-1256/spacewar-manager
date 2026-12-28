// SPDX-License-Identifier: MIT
//
// How Windows itself is set up, for the diagnostics page: test signing, the desktop window manager, and
// the registry values that spacewar-doctor.ps1 checks as well. Reads only, except ClearSensorGuard().
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winternl.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace epi {
namespace sys {

struct PlatformInfo {
    bool Known = false;
    int64_t At = 0;                             // seconds since 1970
    std::optional<bool> TestSigning;
    int DwmMb = -1;                             // working set, -1: not known
    std::optional<DWORD> AutoGuard, SleepStudyDisabled, HibernateEnabled, SlateMode, Qci2cStart;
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
// Needs administrator rights. Counts from the next start of the driver on.
inline LSTATUS ClearSensorGuard()
{
    HKEY key = nullptr;
    LSTATUS status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kSensorParameters, 0, KEY_SET_VALUE, &key);
    if (status != ERROR_SUCCESS) return status;
    const DWORD zero = 0;
    status = RegSetValueExW(key, L"AutoGuard", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&zero), sizeof(zero));
    RegCloseKey(key);
    return status;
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
    out.SleepStudyDisabled = ReadNumber(L"SYSTEM\\CurrentControlSet\\Control\\Power", L"SleepStudyDisabled");
    out.HibernateEnabled = ReadNumber(L"SYSTEM\\CurrentControlSet\\Control\\Power", L"HibernateEnabled");
    out.SlateMode = ReadNumber(L"SYSTEM\\CurrentControlSet\\Control\\PriorityControl", L"ConvertibleSlateMode");
    out.Qci2cStart = ReadNumber(L"SYSTEM\\CurrentControlSet\\Services\\qci2c", L"Start");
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
