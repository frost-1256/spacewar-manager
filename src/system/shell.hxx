// SPDX-License-Identifier: MIT
//
// Small things of Windows: automatic rotation, administrator rights, and programs that are started.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "platform.hxx"
#include "ufs.hxx"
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
inline std::wstring CurrentExePath(DWORD* outErr = nullptr)
{
    std::vector<wchar_t> path(MAX_PATH);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) { if (outErr) *outErr = GetLastError(); return {}; }
        if (length < path.size()) return std::wstring(path.data(), length);
        path.resize(path.size() * 2);
    }
}
// Runs this executable elevated with --reset-sensor-guard (UAC) and maps its exit code back to GuardOutcome.
inline GuardOutcome ResetAndStartSensorRpcElevated(HWND window)
{
    DWORD pathErr = ERROR_SUCCESS;
    const std::wstring program = CurrentExePath(&pathErr);
    if (program.empty()) return {GuardActionResult::ElevationFailed, pathErr};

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
// Runs this executable elevated with --query-ufs <tempPath> (UAC) and parses live Layer 2/3 UFS info.
inline UfsQueryOutcome QueryUfsElevated(HWND window, UfsInfo* out)
{
    DWORD pathErr = ERROR_SUCCESS;
    const std::wstring program = CurrentExePath(&pathErr);
    if (program.empty()) return {UfsQueryResult::Failed, pathErr};

    wchar_t tempDir[MAX_PATH] = {};
    const DWORD dirLen = GetTempPathW(static_cast<DWORD>(std::size(tempDir)), tempDir);
    if (dirLen == 0 || dirLen >= std::size(tempDir)) return {UfsQueryResult::Failed, GetLastError()};
    const std::wstring tempFile = std::wstring(tempDir) + L"spacewar_ufs_" +
                                  std::to_wstring(GetCurrentProcessId()) + L"_" +
                                  std::to_wstring(GetTickCount64()) + L".json";
    const std::wstring params = L"--query-ufs \"" + tempFile + L"\"";

    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = window;
    info.lpVerb = L"runas";
    info.lpFile = program.c_str();
    info.lpParameters = params.c_str();
    info.nShow = SW_HIDE;
    const BOOL launched = ShellExecuteExW(&info);
    const DWORD launchError = launched ? ERROR_SUCCESS : GetLastError();
    if (SUCCEEDED(com)) CoUninitialize();

    if (!launched) {
        if (launchError == ERROR_CANCELLED) return {UfsQueryResult::Cancelled, launchError};
        return {UfsQueryResult::Failed, launchError};
    }
    if (!info.hProcess) return {UfsQueryResult::Failed, ERROR_INVALID_HANDLE};

    const DWORD waited = WaitForSingleObject(info.hProcess, 8000);
    if (waited != WAIT_OBJECT_0) {
        const DWORD err = waited == WAIT_TIMEOUT ? WAIT_TIMEOUT : GetLastError();
        CloseHandle(info.hProcess);
        DeleteFileW(tempFile.c_str());
        return {UfsQueryResult::Failed, err};
    }
    DWORD exitCode = 1;
    const BOOL gotCode = GetExitCodeProcess(info.hProcess, &exitCode);
    const DWORD codeErr = gotCode ? ERROR_SUCCESS : GetLastError();
    CloseHandle(info.hProcess);
    if (!gotCode || exitCode != 0) {
        DeleteFileW(tempFile.c_str());
        return {UfsQueryResult::Failed, gotCode ? ERROR_GEN_FAILURE : codeErr};
    }

    std::string json;
    HANDLE hFile = CreateFileW(tempFile.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE) {
        char buf[4096];
        DWORD read = 0;
        while (ReadFile(hFile, buf, sizeof(buf), &read, nullptr) && read > 0) {
            if (json.size() + read > 65536) break;
            json.append(buf, read);
        }
        CloseHandle(hFile);
    }
    DeleteFileW(tempFile.c_str());
    if (json.empty() || !ParseUfsLive(json, out)) return {UfsQueryResult::Failed, ERROR_INVALID_DATA};
    return {UfsQueryResult::Ok, ERROR_SUCCESS};
}

} // namespace sys
} // namespace epi
