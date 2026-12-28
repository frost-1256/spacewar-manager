// SPDX-License-Identifier: MIT
//
// Battery Share, the rear LED and a USB charger all load the boost converter of the PMIC. Two of them at
// once have switched the phone off without any warning (Battery Share with a USB-PD charger, and with the
// LED at 300 mA). Whoever wants to switch Battery Share or the light on has to go through Guard: one at a
// time, and only after the other driver has told its real state a moment ago. So it also sees what the
// camera app, epiport.exe or another program has switched on, and not only this program.
#pragma once
#include "device_link.hxx"
#include "../ioctl/layout.hxx"
#include <functional>
#include <mutex>

namespace epi {
namespace boost {

enum class Block { None, Usb, Light, Share, Unknown };

// The answer of a driver. Absent: not installed, so what it controls is off. Unknown: it is there but does not answer.
enum class Answer { Absent, Unknown, Known };
struct PortSeen { Answer Is = Answer::Absent; EPIPORT_STATUS Status = {}; };
struct LightSeen { Answer Is = Answer::Absent; EPIFLASH_STATUS Status = {}; };

inline constexpr ULONG kUsbPowerMv = 1000;      // VBUS from here on counts, as in the driver

inline bool ShareOn(const EPIPORT_STATUS& s) { return (s.Flags & EPIPORT_FLAG_REVERSE) != 0 || ((s.Valid & EPIPORT_VALID_WIRELESS) != 0 && s.TxOn != 0); }
inline bool LightOn(const EPIFLASH_STATUS& s) { return s.Mode != EPIFLASH_MODE_OFF || (s.Blocked & EPIFLASH_BLOCK_IN_USE) != 0; }
// What is really wrong with the LED. EPIFLASH_BLOCK_REVERSE is no trouble but the interlock of the driver, and it only
// tells what the last check has found: it stays set after Battery Share has ended, until the light is switched on again.
// So whether the light can be used now is up to ShareOn(), never to this bit.
inline ULONG LightTrouble(const EPIFLASH_STATUS& s) { return s.Blocked & ~(EPIFLASH_BLOCK_IN_USE | EPIFLASH_BLOCK_REVERSE); }
// Power from USB. A wireless charger has a rule of its own in the driver.
inline bool UsbPower(const EPIPORT_STATUS& s)
{
    const bool wireless = (s.Valid & EPIPORT_VALID_WIRELESS) != 0 && s.WirelessOnline != 0;
    return ((s.Flags & (EPIPORT_FLAG_ONLINE | EPIPORT_FLAG_CHARGING)) != 0 && !wireless) || ((s.Valid & EPIPORT_VALID_VBUS) != 0 && (s.UsbOnline != 0 || s.VbusMv >= kUsbPowerMv)) ||
           ((s.Valid & EPIPORT_VALID_USB) != 0 && s.Partner == EPIPORT_PARTNER_CHARGER) || s.ReverseBlocker == EPIPORT_REVERSE_USB;
}
inline Block ForShare(const PortSeen& port, const LightSeen& light)
{
    if (port.Is == Answer::Unknown || light.Is == Answer::Unknown) return Block::Unknown;
    if (port.Is == Answer::Known && UsbPower(port.Status)) return Block::Usb;
    if (port.Is == Answer::Known && port.Status.ReverseBlocker == EPIPORT_REVERSE_FLASH) return Block::Light;
    return light.Is == Answer::Known && LightOn(light.Status) ? Block::Light : Block::None;
}
inline Block ForLight(const PortSeen& port)
{
    if (port.Is == Answer::Unknown) return Block::Unknown;
    return port.Is == Answer::Known && ShareOn(port.Status) ? Block::Share : Block::None;
}

// Opens the driver only for this question. The buffer is larger than needed: other versions of the driver have
// the same beginning of the status.
template <class T> Answer Ask(const wchar_t* path, DWORD code, T* status)
{
    const HANDLE device = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (device == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Answer::Absent : Answer::Unknown;
    }
    BYTE buffer[sizeof(T) + 64] = {};
    DWORD written = 0;
    const bool ok = DeviceIoControl(device, code, nullptr, 0, buffer, sizeof(buffer), &written, nullptr) && written >= 3 * sizeof(ULONG);
    CloseHandle(device);
    if (!ok) return Answer::Unknown;
    memcpy(status, buffer, sizeof(T));
    return Answer::Known;
}
inline PortSeen AskPort() { PortSeen s; s.Is = Ask(EPIPORT_USER_PATH, IOCTL_EPIPORT_STATUS, &s.Status); return s; }
inline LightSeen AskLight() { LightSeen s; s.Is = Ask(EPIFLASH_USER_PATH, IOCTL_EPIFLASH_STATUS, &s.Status); return s; }

class Guard {
public:
    Guard() = default;
    Guard(std::function<PortSeen()> port, std::function<LightSeen()> light) : port_(std::move(port)), light_(std::move(light)) {}

    // on: the request that switches it on. It runs only if the result is None, and nobody else gets a turn
    // between the question and the request.
    Block Share(const std::function<void()>& on)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        const Block block = ForShare(port_(), light_());
        if (block == Block::None) on();
        return block;
    }
    Block Light(const std::function<void()>& on)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        const Block block = ForLight(port_());
        if (block == Block::None) on();
        return block;
    }

private:
    std::mutex mutex_;
    std::function<PortSeen()> port_ = AskPort;
    std::function<LightSeen()> light_ = AskLight;
};

inline const wchar_t* Text(Block block, bool japanese)
{
    switch (block) {
    case Block::Usb: return japanese ? L"USB 充電器接続中は使用不可（瞬断防止）" : L"Unavailable while USB charger is connected (prevents power cut)";
    case Block::Light: return japanese ? L"ライト点灯中は使用不可（昇圧保護）" : L"Unavailable while flashlight is on (PMIC boost protection)";
    case Block::Share: return japanese ? L"バッテリーシェア中は使用不可（昇圧保護）" : L"Unavailable while Battery Share is on (PMIC boost protection)";
    case Block::Unknown: return japanese ? L"安全を確認できないため使用不可（昇圧保護）" : L"Unavailable: the state of the other driver cannot be read (PMIC boost protection)";
    default: return L"";
    }
}

} // namespace boost
} // namespace epi
