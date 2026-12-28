// SPDX-License-Identifier: MIT
//
// Start with Windows: the value SpacewarManager in HKCU\...\CurrentVersion\Run. When the user
// switches it off in Settings > Apps > Startup, Windows keeps that value and notes the decision
// under StartupApproved, so both are read.
//
// With a hive file, everything happens in that private registry file and HKCU is never opened.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace epi {
namespace ui {

inline constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr wchar_t kApprovedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
inline constexpr wchar_t kRunValue[] = L"SpacewarManager";
// The entries of the three single programs that Spacewar Manager replaces
inline constexpr const wchar_t* kLegacyValues[] = {L"EpiPortStudio", L"EpiGlyphStudio", L"EpiHapticsStudio"};
inline constexpr int kLegacyCount = 3;

inline std::wstring AutostartCommand(const std::wstring& program) { return L"\"" + program + L"\" --minimized"; }
inline std::wstring ProgramPath()
{
    std::vector<wchar_t> path(MAX_PATH);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) return {};
        if (length < path.size()) return std::wstring(path.data(), length);
        path.resize(path.size() * 2);
    }
}

class Autostart {
public:
    explicit Autostart(std::wstring program = ProgramPath(), std::wstring hive = {}) : command_(AutostartCommand(program)), hive_(std::move(hive)) {}

    // Windows will start this very program. An entry for a copy elsewhere does not count.
    bool Enabled() const
    {
        const Root root(hive_);
        std::wstring command;
        return root.Key && ReadCommand(root.Key, &command) && CompareStringOrdinal(command.c_str(), -1, command_.c_str(), -1, TRUE) == CSTR_EQUAL && !Refused(root.Key);
    }
    LSTATUS Set(bool on) const
    {
        const Root root(hive_);
        if (!root.Key) return root.Error;
        if (!on) {
            const LSTATUS status = RegDeleteKeyValueW(root.Key, kRunKey, kRunValue);
            return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS : status;
        }
        const LSTATUS status = RegSetKeyValueW(root.Key, kRunKey, kRunValue, REG_SZ, command_.c_str(), static_cast<DWORD>((command_.size() + 1) * sizeof(wchar_t)));
        // Switched on here by the user: this is newer than an old "off" in the settings of Windows.
        if (status == ERROR_SUCCESS && Refused(root.Key)) return RegDeleteKeyValueW(root.Key, kApprovedKey, kRunValue);
        return status;
    }

    // Bit n: kLegacyValues[n] is there and Windows would start it.
    uint32_t Legacy() const
    {
        const Root root(hive_);
        uint32_t found = 0;
        std::wstring ignored;
        for (int i = 0; root.Key && i < kLegacyCount; ++i) if (ReadCommand(root.Key, &ignored, kLegacyValues[i]) && !Refused(root.Key, kLegacyValues[i])) found |= 1u << i;
        return found;
    }
    // Removes only these three values. The programs stay where they are.
    LSTATUS RemoveLegacy() const
    {
        const Root root(hive_);
        if (!root.Key) return root.Error;
        LSTATUS result = ERROR_SUCCESS;
        for (const wchar_t* name : kLegacyValues) {
            const LSTATUS status = RegDeleteKeyValueW(root.Key, kRunKey, name);
            if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND && status != ERROR_PATH_NOT_FOUND) result = status;
            (void)RegDeleteKeyValueW(root.Key, kApprovedKey, name);
        }
        return result;
    }

private:
    struct Root {
        HKEY Key = HKEY_CURRENT_USER;
        LSTATUS Error = ERROR_SUCCESS;
        bool Private;
        explicit Root(const std::wstring& hive) : Private(!hive.empty())
        {
            if (!Private) return;
            Key = nullptr;                      // never fall back to HKCU
            Error = RegLoadAppKeyW(hive.c_str(), &Key, KEY_ALL_ACCESS, 0, 0);
            if (Error != ERROR_SUCCESS) Key = nullptr;
        }
        ~Root() { if (Private && Key) RegCloseKey(Key); }
        Root(const Root&) = delete;
        Root& operator=(const Root&) = delete;
    };
    static bool ReadCommand(HKEY root, std::wstring* command, const wchar_t* name = kRunValue)
    {
        DWORD bytes = 0;
        if (RegGetValueW(root, kRunKey, name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS) return false;
        std::vector<wchar_t> text(bytes / sizeof(wchar_t) + 1);
        bytes = static_cast<DWORD>(text.size() * sizeof(wchar_t));
        if (RegGetValueW(root, kRunKey, name, RRF_RT_REG_SZ, nullptr, text.data(), &bytes) != ERROR_SUCCESS) return false;
        *command = text.data();
        return true;
    }
    // The first byte is odd if the user has switched the entry off.
    static bool Refused(HKEY root, const wchar_t* name = kRunValue)
    {
        BYTE data[64] = {};
        DWORD bytes = sizeof(data);
        return RegGetValueW(root, kApprovedKey, name, RRF_RT_REG_BINARY, nullptr, data, &bytes) == ERROR_SUCCESS && bytes != 0 && (data[0] & 1) != 0;
    }

    std::wstring command_, hive_;
};

} // namespace ui
} // namespace epi
