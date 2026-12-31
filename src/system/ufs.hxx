// SPDX-License-Identifier: MIT
//
// UFS 3-layer protection status and JEDEC UFS Health / Flags reader:
//   Layer 1 (OS registry, non-elevated): DisableDeleteNotify, HiberbootEnabled, Disk LowerFilters, EpiUfsGuard Start.
//   Layer 2 (KMDF \\.\EpiUfsGuard):     IOCTL_EPIUFSGUARD_STATS (admin/SYSTEM SDDL).
//   Layer 3 (\\.\PhysicalDrive0):        IOCTL_STORAGE_QUERY_PROPERTY ProtocolTypeUfs (IDN=0x09 health, IDN=0x02..0x04 flags).
// Strictly read-only, zero PII.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../common/json.hxx"
#include "../ioctl/epiufsguard_ioctl.h"
#include <windows.h>
#ifndef _WINIOCTL_
#include <winioctl.h>
#endif
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace epi {
namespace sys {

enum class UfsQueryResult { None, Ok, Cancelled, Failed };
struct UfsQueryOutcome {
    UfsQueryResult Result = UfsQueryResult::None;
    DWORD Error = ERROR_SUCCESS;
};

struct UfsInfo {
    bool Known = false;
    // Layer 1: OS registry (works without elevation)
    std::optional<DWORD> DisableDeleteNotify;   // 1 = TRIM/UNMAP disabled (safe)
    std::optional<DWORD> HiberbootEnabled;      // 0 = Fast Startup disabled (safe)
    std::optional<bool> LowerFilterPresent;     // DiskDrive class LowerFilters contains EpiUfsGuard
    std::optional<DWORD> ServiceStart;          // Services\EpiUfsGuard\Start (0 = SERVICE_BOOT_START)
    // Layer 2: KMDF \\.\EpiUfsGuard live stats
    bool LiveStatsOk = false;
    bool LiveNeedsAdmin = false;
    DWORD StatsError = ERROR_SUCCESS;
    uint32_t ActiveFilterCount = 0;
    uint32_t UfsDisksSeen = 0;
    uint32_t UfsUnresolvedSeen = 0;
    uint32_t ProtectedLunMask = 0;
    uint64_t UnmapSwallowed = 0;
    uint64_t WriteBlocked = 0;
    uint64_t ModeSenseWpPatched = 0;
    uint64_t IsWritableBlocked = 0;
    // Layer 3: JEDEC UFS Health Descriptor (IDN=0x09) & Flags (IDN=0x02..0x04)
    bool HealthOk = false;
    bool FlagsOk = false;
    DWORD HealthError = ERROR_SUCCESS;
    std::optional<uint8_t> PreEolInfo;          // 0x01=Normal, 0x02=Warning, 0x03=Critical
    std::optional<uint8_t> LifeTimeEstA;        // 0x01=0-10% .. 0x0A=90-100%, 0x0B=>100%
    std::optional<uint8_t> LifeTimeEstB;
    std::optional<uint8_t> PermanentWpEn;       // IDN=0x02 (0 safe)
    std::optional<uint8_t> PowerOnWpEn;         // IDN=0x03 (1 = HW WP active)
    std::optional<uint8_t> BackgroundOpsEn;     // IDN=0x04
};

inline constexpr wchar_t kDiskClassKey[] = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e967-e325-11ce-bfc1-08002be10318}";
inline constexpr wchar_t kFileSystemKey[] = L"SYSTEM\\CurrentControlSet\\Control\\FileSystem";
inline constexpr wchar_t kPowerSessionKey[] = L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Power";
inline constexpr wchar_t kUfsGuardServiceKey[] = L"SYSTEM\\CurrentControlSet\\Services\\EpiUfsGuard";

inline std::wstring UfsPreEolText(uint8_t value, bool japanese)
{
    switch (value) {
    case 0x01: return japanese ? L"正常 (<80%)" : L"Normal (<80%)";
    case 0x02: return japanese ? L"注意 (>=80%)" : L"Warning (>=80%)";
    case 0x03: return japanese ? L"危険 (予備ブロック枯渇)" : L"Critical (exhausted)";
    case 0x00: return japanese ? L"未定義" : L"Not defined";
    default:   return japanese ? L"不明" : L"Unknown";
    }
}

inline std::wstring UfsLifeTimeText(uint8_t value)
{
    if (value >= 0x01 && value <= 0x0A) {
        const int lo = (static_cast<int>(value) - 1) * 10;
        const int hi = lo + 10;
        return std::to_wstring(lo) + L"\u2013" + std::to_wstring(hi) + L"%";
    }
    if (value == 0x0B) return L">100%";
    return L"\u2013";
}

inline std::wstring UfsLunMaskText(uint32_t mask)
{
    wchar_t hex[16] = {};
    (void)_snwprintf_s(hex, _countof(hex), _TRUNCATE, L"0x%02X", mask & 0xFFu);
    std::wstring parts;
    for (int bit = 1; bit < 8; ) {
        if ((mask & (1u << bit)) == 0) { ++bit; continue; }
        int end = bit;
        while (end + 1 < 8 && (mask & (1u << (end + 1))) != 0) ++end;
        if (!parts.empty()) parts += L", ";
        parts += end > bit ? (std::to_wstring(bit) + L"\u2013" + std::to_wstring(end)) : std::to_wstring(bit);
        bit = end + 1;
    }
    if (parts.empty()) return hex;
    return std::wstring(hex) + L" (LUN " + parts + L" R/O)";
}

namespace ufs_detail {

inline std::optional<DWORD> ReadDword(const wchar_t* key, const wchar_t* value)
{
    DWORD data = 0, size = sizeof(data);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_DWORD, nullptr, &data, &size) != ERROR_SUCCESS) return {};
    return data;
}

inline std::optional<bool> ReadMultiSzContains(const wchar_t* subkey, const wchar_t* valueName, const wchar_t* target)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return {};
    DWORD type = 0, bytes = 0;
    const LSTATUS probe = RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &bytes);
    if (probe == ERROR_FILE_NOT_FOUND) {
        RegCloseKey(key);
        return false;
    }
    if (probe != ERROR_SUCCESS || type != REG_MULTI_SZ || bytes < sizeof(wchar_t)) {
        RegCloseKey(key);
        return {};
    }
    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 2, L'\0');
    DWORD got = static_cast<DWORD>((buffer.size() - 2) * sizeof(wchar_t));
    const LSTATUS st = RegQueryValueExW(key, valueName, nullptr, &type, reinterpret_cast<BYTE*>(buffer.data()), &got);
    RegCloseKey(key);
    if (st != ERROR_SUCCESS || type != REG_MULTI_SZ) return {};
    for (const wchar_t* p = buffer.data(); *p; p += wcslen(p) + 1) {
        if (CompareStringOrdinal(p, -1, target, -1, TRUE) == CSTR_EQUAL) return true;
    }
    return false;
}

// Mirrors spacewar-ufs-guard/src/cli/epiufsguardctl.cpp QueryUfsProtocolData verbatim.
inline BOOL QueryUfsProtocolData(HANDLE hDisk, STORAGE_PROPERTY_ID propId,
                                 STORAGE_PROTOCOL_UFS_DATA_TYPE dataType,
                                 uint32_t idn, uint32_t index,
                                 uint8_t* outData, uint32_t outCap, uint32_t* outLen,
                                 DWORD* outErr)
{
    const size_t qOff = FIELD_OFFSET(STORAGE_PROPERTY_QUERY, AdditionalParameters);
    const size_t hdrSize = qOff + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
    const size_t totalSize = hdrSize + outCap;
    uint8_t stackBuf[512];
    if (totalSize > sizeof(stackBuf)) {
        if (outErr) *outErr = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    memset(stackBuf, 0, totalSize);

    auto* q = reinterpret_cast<STORAGE_PROPERTY_QUERY*>(stackBuf);
    q->PropertyId = propId;
    q->QueryType = PropertyStandardQuery;

    auto* psd = reinterpret_cast<STORAGE_PROTOCOL_SPECIFIC_DATA*>(stackBuf + qOff);
    psd->ProtocolType = ProtocolTypeUfs;
    psd->DataType = static_cast<DWORD>(dataType);
    psd->ProtocolDataRequestValue = idn;
    psd->ProtocolDataRequestSubValue = index;
    psd->ProtocolDataOffset = sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
    psd->ProtocolDataLength = outCap;

    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(hDisk, IOCTL_STORAGE_QUERY_PROPERTY,
                                    stackBuf, static_cast<DWORD>(totalSize),
                                    stackBuf, static_cast<DWORD>(totalSize),
                                    &returned, nullptr);
    if (!ok) {
        if (outErr) *outErr = GetLastError();
        return FALSE;
    }
    auto* desc = reinterpret_cast<STORAGE_PROTOCOL_DATA_DESCRIPTOR*>(stackBuf);
    if (returned < sizeof(STORAGE_PROTOCOL_DATA_DESCRIPTOR)) {
        if (outErr) *outErr = ERROR_INVALID_DATA;
        return FALSE;
    }
    const DWORD dataOff = FIELD_OFFSET(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData) +
                          desc->ProtocolSpecificData.ProtocolDataOffset;
    const DWORD dataLen = desc->ProtocolSpecificData.ProtocolDataLength;
    if (dataOff > returned || dataLen > returned - dataOff || dataLen > outCap) {
        if (outErr) *outErr = ERROR_INVALID_DATA;
        return FALSE;
    }
    if (dataLen > 0) memcpy(outData, stackBuf + dataOff, dataLen);
    if (outLen) *outLen = dataLen;
    if (outErr) *outErr = ERROR_SUCCESS;
    return TRUE;
}

inline void QueryLiveStats(UfsInfo* out)
{
    HANDLE h = CreateFileW(EPIUFSGUARD_USER_PATH, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        out->StatsError = err;
        if (err == ERROR_ACCESS_DENIED) out->LiveNeedsAdmin = true;
        return;
    }
    EPIUFSGUARD_STATS stats = {};
    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(h, IOCTL_EPIUFSGUARD_STATS, nullptr, 0, &stats, sizeof(stats), &returned, nullptr);
    const DWORD ioctlErr = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(h);
    if (!ok) {
        out->StatsError = ioctlErr;
        if (ioctlErr == ERROR_ACCESS_DENIED) out->LiveNeedsAdmin = true;
        return;
    }
    if (returned < sizeof(stats) || stats.abiVersion != EPIUFSGUARD_ABI_VERSION) {
        out->StatsError = ERROR_INVALID_DATA;
        return;
    }
    out->LiveStatsOk = true;
    out->StatsError = ERROR_SUCCESS;
    out->ActiveFilterCount = stats.activeFilterCount;
    out->UfsDisksSeen = stats.ufsDisksSeen;
    out->UfsUnresolvedSeen = stats.ufsUnresolvedSeen;
    out->ProtectedLunMask = stats.protectedLunMask;
    out->UnmapSwallowed = stats.unmapSwallowed;
    out->WriteBlocked = stats.writeBlocked;
    out->ModeSenseWpPatched = stats.modeSenseWpPatched;
    out->IsWritableBlocked = stats.isWritableBlocked;
}

inline void QueryLiveHealth(UfsInfo* out)
{
    HANDLE h = CreateFileW(L"\\\\.\\PhysicalDrive0", GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        out->HealthError = err;
        if (err == ERROR_ACCESS_DENIED) out->LiveNeedsAdmin = true;
        return;
    }
    uint8_t buf[128] = {};
    uint32_t len = 0;
    DWORD err = 0;
    STORAGE_PROPERTY_ID usedProp = StorageDeviceProtocolSpecificProperty;
    BOOL ok = QueryUfsProtocolData(h, StorageDeviceProtocolSpecificProperty,
                                   UfsDataTypeQueryDescriptor, 0x09U, 0U, buf, 64U, &len, &err);
    if (!ok) {
        usedProp = StorageAdapterProtocolSpecificProperty;
        ok = QueryUfsProtocolData(h, StorageAdapterProtocolSpecificProperty,
                                  UfsDataTypeQueryDescriptor, 0x09U, 0U, buf, 64U, &len, &err);
    }
    if (ok && len >= 5U) {
        out->HealthOk = true;
        out->HealthError = ERROR_SUCCESS;
        out->PreEolInfo = buf[2];
        out->LifeTimeEstA = buf[3];
        out->LifeTimeEstB = buf[4];
    } else {
        out->HealthError = ok ? ERROR_INVALID_DATA : err;
    }

    auto queryFlag = [&](uint32_t idn, std::optional<uint8_t>* target) {
        uint8_t fbuf[8] = {};
        uint32_t flen = 0;
        DWORD ferr = 0;
        if (QueryUfsProtocolData(h, usedProp, UfsDataTypeQueryFlag, idn, 0U, fbuf, 4U, &flen, &ferr) && flen >= 1U) {
            *target = fbuf[0];
            return true;
        }
        return false;
    };
    const bool fPerm = queryFlag(0x02U, &out->PermanentWpEn);
    const bool fPwr = queryFlag(0x03U, &out->PowerOnWpEn);
    const bool fBg = queryFlag(0x04U, &out->BackgroundOpsEn);
    out->FlagsOk = fPerm || fPwr || fBg;
    CloseHandle(h);
}

inline void SetOptU8(ui::Json* obj, const char* key, const std::optional<uint8_t>& v)
{
    if (v) obj->Set(key, ui::Json::Num(static_cast<double>(*v)));
}

inline std::optional<uint8_t> ReadOptU8(const ui::Json& obj, const char* key)
{
    const ui::Json* p = obj.Find(key);
    if (!p || p->Kind != ui::Json::Type::Number || p->Number < 0 || p->Number > 255) return {};
    return static_cast<uint8_t>(p->Number);
}

inline bool ReadBool(const ui::Json& obj, const char* key)
{
    const ui::Json* p = obj.Find(key);
    return p && p->Kind == ui::Json::Type::Bool && p->Number != 0;
}

inline void SetU64(ui::Json* obj, const char* key, uint64_t v)
{
    obj->Set(key, ui::Json::Str(std::to_string(v)));
}

inline uint64_t ReadU64(const ui::Json& obj, const char* key)
{
    const ui::Json* p = obj.Find(key);
    if (!p) return 0;
    if (p->Kind == ui::Json::Type::String) return _strtoui64(p->String.c_str(), nullptr, 10);
    if (p->Kind == ui::Json::Type::Number && p->Number >= 0) return static_cast<uint64_t>(p->Number);
    return 0;
}

inline uint32_t ReadU32(const ui::Json& obj, const char* key)
{
    const ui::Json* p = obj.Find(key);
    if (!p || p->Kind != ui::Json::Type::Number || p->Number < 0) return 0;
    return static_cast<uint32_t>(p->Number);
}

} // namespace ufs_detail

inline void ReadUfsRegistry(UfsInfo* out)
{
    out->Known = true;
    out->DisableDeleteNotify = ufs_detail::ReadDword(kFileSystemKey, L"DisableDeleteNotify");
    out->HiberbootEnabled = ufs_detail::ReadDword(kPowerSessionKey, L"HiberbootEnabled");
    out->LowerFilterPresent = ufs_detail::ReadMultiSzContains(kDiskClassKey, L"LowerFilters", L"EpiUfsGuard");
    out->ServiceStart = ufs_detail::ReadDword(kUfsGuardServiceKey, L"Start");
}

inline UfsInfo ReadUfs(bool includeLive)
{
    UfsInfo out;
    ReadUfsRegistry(&out);
    if (includeLive) {
        ufs_detail::QueryLiveStats(&out);
        ufs_detail::QueryLiveHealth(&out);
    }
    return out;
}

// Serializes only live Layer 2 + Layer 3 snapshot fields (no PII, no paths).
inline std::string SerializeUfsLive(const UfsInfo& u)
{
    ui::Json root = ui::Json::Obj();
    root.Set("format", ui::Json::Str("SpacewarUfsSnapshot"));
    root.Set("version", ui::Json::Num(1));
    root.Set("liveStatsOk", ui::Json::Bool(u.LiveStatsOk));
    root.Set("statsError", ui::Json::Num(static_cast<double>(u.StatsError)));
    root.Set("activeFilterCount", ui::Json::Num(static_cast<double>(u.ActiveFilterCount)));
    root.Set("ufsDisksSeen", ui::Json::Num(static_cast<double>(u.UfsDisksSeen)));
    root.Set("ufsUnresolvedSeen", ui::Json::Num(static_cast<double>(u.UfsUnresolvedSeen)));
    root.Set("protectedLunMask", ui::Json::Num(static_cast<double>(u.ProtectedLunMask)));
    ufs_detail::SetU64(&root, "unmapSwallowed", u.UnmapSwallowed);
    ufs_detail::SetU64(&root, "writeBlocked", u.WriteBlocked);
    ufs_detail::SetU64(&root, "modeSenseWpPatched", u.ModeSenseWpPatched);
    ufs_detail::SetU64(&root, "isWritableBlocked", u.IsWritableBlocked);
    root.Set("healthOk", ui::Json::Bool(u.HealthOk));
    root.Set("flagsOk", ui::Json::Bool(u.FlagsOk));
    root.Set("healthError", ui::Json::Num(static_cast<double>(u.HealthError)));
    ufs_detail::SetOptU8(&root, "preEolInfo", u.PreEolInfo);
    ufs_detail::SetOptU8(&root, "lifeTimeEstA", u.LifeTimeEstA);
    ufs_detail::SetOptU8(&root, "lifeTimeEstB", u.LifeTimeEstB);
    ufs_detail::SetOptU8(&root, "permanentWpEn", u.PermanentWpEn);
    ufs_detail::SetOptU8(&root, "powerOnWpEn", u.PowerOnWpEn);
    ufs_detail::SetOptU8(&root, "backgroundOpsEn", u.BackgroundOpsEn);
    return root.Write();
}

// Updates only live Layer 2 + Layer 3 fields in *u from JSON generated by --query-ufs.
inline bool ParseUfsLive(const std::string& text, UfsInfo* u)
{
    ui::Json root;
    if (!ui::Json::Parse(text, &root)) return false;
    const ui::Json* fmt = root.Find("format");
    if (!fmt || fmt->Kind != ui::Json::Type::String || fmt->String != "SpacewarUfsSnapshot") return false;
    u->Known = true;
    u->LiveNeedsAdmin = false;
    u->LiveStatsOk = ufs_detail::ReadBool(root, "liveStatsOk");
    u->StatsError = ufs_detail::ReadU32(root, "statsError");
    u->ActiveFilterCount = ufs_detail::ReadU32(root, "activeFilterCount");
    u->UfsDisksSeen = ufs_detail::ReadU32(root, "ufsDisksSeen");
    u->UfsUnresolvedSeen = ufs_detail::ReadU32(root, "ufsUnresolvedSeen");
    u->ProtectedLunMask = ufs_detail::ReadU32(root, "protectedLunMask");
    u->UnmapSwallowed = ufs_detail::ReadU64(root, "unmapSwallowed");
    u->WriteBlocked = ufs_detail::ReadU64(root, "writeBlocked");
    u->ModeSenseWpPatched = ufs_detail::ReadU64(root, "modeSenseWpPatched");
    u->IsWritableBlocked = ufs_detail::ReadU64(root, "isWritableBlocked");
    u->HealthOk = ufs_detail::ReadBool(root, "healthOk");
    u->FlagsOk = ufs_detail::ReadBool(root, "flagsOk");
    u->HealthError = ufs_detail::ReadU32(root, "healthError");
    u->PreEolInfo = ufs_detail::ReadOptU8(root, "preEolInfo");
    u->LifeTimeEstA = ufs_detail::ReadOptU8(root, "lifeTimeEstA");
    u->LifeTimeEstB = ufs_detail::ReadOptU8(root, "lifeTimeEstB");
    u->PermanentWpEn = ufs_detail::ReadOptU8(root, "permanentWpEn");
    u->PowerOnWpEn = ufs_detail::ReadOptU8(root, "powerOnWpEn");
    u->BackgroundOpsEn = ufs_detail::ReadOptU8(root, "backgroundOpsEn");
    return true;
}

inline bool WriteUfsSnapshotFile(const std::wstring& path)
{
    const UfsInfo info = ReadUfs(true);
    const std::string json = SerializeUfsLive(info);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(h, json.data(), static_cast<DWORD>(json.size()), &written, nullptr) &&
                    written == static_cast<DWORD>(json.size());
    CloseHandle(h);
    return ok != FALSE;
}

} // namespace sys
} // namespace epi
