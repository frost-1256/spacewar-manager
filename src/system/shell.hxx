// SPDX-License-Identifier: MIT
//
// Small things of Windows: automatic rotation, administrator rights, and programs that are started.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "platform.hxx"
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <string>
#include <vector>

namespace epi {
namespace sys {

inline constexpr wchar_t kRotationKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AutoRotation";
enum class Rotation { Unknown, Off, On };

inline Rotation ReadRotation()
{
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, kRotationKey, L"Enable", RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &value, &size) != ERROR_SUCCESS) return Rotation::Unknown;
    return value != 0 ? Rotation::On : Rotation::Off;
}
// Needs administrator rights.
inline LSTATUS WriteRotation(bool on)
{
    HKEY key = nullptr;
    LSTATUS status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kRotationKey, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &key);
    if (status != ERROR_SUCCESS) return status;
    const DWORD value = on ? 1 : 0;
    status = RegSetValueExW(key, L"Enable", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(key);
    return status;
}
inline bool Elevated()
{
    HANDLE token = nullptr;
    TOKEN_ELEVATION elevation = {};
    DWORD size = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    const bool elevated = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) && elevation.TokenIsElevated != 0;
    CloseHandle(token);
    return elevated;
}
// target: a program or an address like ms-settings:display.
inline bool Launch(HWND window, const wchar_t* target) { return reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", target, nullptr, nullptr, SW_SHOWNORMAL)) > 32; }
// Ends dwm.exe; Windows starts it again at once. Asks for administrator rights.
inline bool RestartDwm(HWND window)
{
    wchar_t folder[MAX_PATH] = {};
    const UINT length = GetSystemDirectoryW(folder, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return false;
    const std::wstring program = std::wstring(folder) + L"\\taskkill.exe";
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = window;
    info.lpVerb = L"runas";
    info.lpFile = program.c_str();
    info.lpParameters = L"/f /im dwm.exe";
    info.nShow = SW_HIDE;
    return ShellExecuteExW(&info) != FALSE;
}
// Runs this executable elevated with --reset-sensor-guard (UAC) and maps its exit code back to GuardOutcome.
inline GuardOutcome ResetAndStartSensorRpcElevated(HWND window)
{
    std::vector<wchar_t> path(MAX_PATH);
    std::wstring program;
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) return {GuardActionResult::ElevationFailed, GetLastError()};
        if (length < path.size()) { program.assign(path.data(), length); break; }
        path.resize(path.size() * 2);
    }

    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = window;
    info.lpVerb = L"runas";
    info.lpFile = program.c_str();
    info.lpParameters = L"--reset-sensor-guard";
    info.nShow = SW_HIDE;
    const BOOL launched = ShellExecuteExW(&info);
    const DWORD launchError = launched ? ERROR_SUCCESS : GetLastError();
    if (SUCCEEDED(com)) CoUninitialize();

    if (!launched) {
        if (launchError == ERROR_CANCELLED) return {GuardActionResult::Cancelled, launchError};
        return {GuardActionResult::ElevationFailed, launchError};
    }
    if (!info.hProcess) return {GuardActionResult::ElevationFailed, ERROR_INVALID_HANDLE};

    const DWORD waited = WaitForSingleObject(info.hProcess, 8000);
    if (waited != WAIT_OBJECT_0) {
        const DWORD err = waited == WAIT_TIMEOUT ? WAIT_TIMEOUT : GetLastError();
        CloseHandle(info.hProcess);
        return {GuardActionResult::ElevationFailed, err};
    }
    DWORD exitCode = 0;
    const BOOL gotCode = GetExitCodeProcess(info.hProcess, &exitCode);
    const DWORD codeErr = gotCode ? ERROR_SUCCESS : GetLastError();
    CloseHandle(info.hProcess);
    if (!gotCode) return {GuardActionResult::ElevationFailed, codeErr};
    return DecodeGuardExitCode(exitCode);
}

} // namespace sys
} // namespace epi
