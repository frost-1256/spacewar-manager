// SPDX-License-Identifier: MIT
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <initguid.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <fstream>
#include <sstream>
#include <string>

namespace epi {
namespace app {

inline std::wstring DataFolder()
{
    PWSTR path = nullptr;
    std::wstring folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &path))) folder = std::wstring(path) + L"\\SpacewarManager";
    CoTaskMemFree(path);
    if (!folder.empty()) CreateDirectoryW(folder.c_str(), nullptr);
    return folder;
}
inline bool ReadFileText(const std::wstring& path, std::string* text)
{
    std::ifstream file(path.c_str(), std::ios::binary | std::ios::ate);
    if (!file || file.tellg() > 8 * 1024 * 1024) return false;
    file.seekg(0);
    std::stringstream content;
    content << file.rdbuf();
    *text = content.str();
    return true;
}
// First to a new file: a crash does not leave half a file behind.
inline bool WriteFileText(const std::wstring& path, const std::string& text)
{
    const std::wstring part = path + L".tmp";
    {
        std::ofstream file(part.c_str(), std::ios::binary | std::ios::trunc);
        file << text;
        file.close();
        if (!file) return false;
    }
    if (MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(part.c_str());
    return false;
}

} // namespace app
} // namespace epi
