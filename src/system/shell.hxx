// SPDX-License-Identifier: MIT
//
// Small things of Windows: automatic rotation, administrator rights, and programs that are started.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <string>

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

} // namespace sys
} // namespace epi
