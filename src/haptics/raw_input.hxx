// SPDX-License-Identifier: MIT
//
// Touches, keys and clicks of the whole session through Raw Input. Only what is switched on is
// registered. Window thread only.
#pragma once
#include <windows.h>
#include <hidusage.h>
#include <hidsdi.h>
#include <memory>
#include <vector>
#include "feedback.hxx"

namespace epi {
namespace motor {

// Takes the contacts out of the reports of one touch screen.
class TouchReader {
public:
    explicit TouchReader(HANDLE device)
    {
        UINT size = 0;
        if (GetRawInputDeviceInfoW(device, RIDI_PREPARSEDDATA, nullptr, &size) != 0 || size == 0) return;
        data_.resize(size);
        if (GetRawInputDeviceInfoW(device, RIDI_PREPARSEDDATA, data_.data(), &size) == static_cast<UINT>(-1)) { data_.clear(); return; }
        HIDP_CAPS caps = {};
        if (HidP_GetCaps(Preparsed(), &caps) != HIDP_STATUS_SUCCESS) return;
        // One Contact Identifier for each finger that fits into a report.
        USHORT count = caps.NumberInputValueCaps;
        std::vector<HIDP_VALUE_CAPS> values(count);
        if (count != 0 && HidP_GetSpecificValueCaps(HidP_Input, kDigitizer, 0, kContactId, values.data(), &count, Preparsed()) == HIDP_STATUS_SUCCESS)
            for (USHORT i = 0; i < count; ++i) fingers_.push_back(values[i].LinkCollection);
        usages_.resize(std::max<ULONG>(1, HidP_MaxUsageListLength(HidP_Input, kDigitizer, Preparsed())));
    }

    // Returns the number of new contacts in all reports of this message.
    int Feed(const RAWHID& hid, double now, double bounce)
    {
        int fresh = 0;
        for (DWORD i = 0; i < hid.dwCount && !fingers_.empty(); ++i) {
            PCHAR report = reinterpret_cast<PCHAR>(const_cast<BYTE*>(hid.bRawData)) + static_cast<size_t>(i) * hid.dwSizeHid;
            contacts_.clear();
            for (const USHORT finger : fingers_) {
                ULONG id = 0, usages = static_cast<ULONG>(usages_.size());
                if (HidP_GetUsageValue(HidP_Input, kDigitizer, finger, kContactId, &id, Preparsed(), report, hid.dwSizeHid) != HIDP_STATUS_SUCCESS) continue;
                bool tip = false;
                if (HidP_GetUsages(HidP_Input, kDigitizer, finger, usages_.data(), &usages, Preparsed(), report, hid.dwSizeHid) == HIDP_STATUS_SUCCESS)
                    for (ULONG u = 0; u < usages; ++u) tip = tip || usages_[u] == kTipSwitch;
                contacts_.push_back({id, tip});
            }
            if (contacts_.empty()) continue;            // a report about something else
            ULONG count = 0;
            const bool counted = HidP_GetUsageValue(HidP_Input, kDigitizer, 0, kContactCount, &count, Preparsed(), report, hid.dwSizeHid) == HIDP_STATUS_SUCCESS;
            fresh += tracker_.Feed(counted ? static_cast<int>(std::min<ULONG>(count, 256)) : -1, contacts_.data(), contacts_.size(), now, bounce);
        }
        return fresh;
    }
    bool Down() const { return tracker_.Down(); }

private:
    static constexpr USAGE kDigitizer = 0x0D, kTipSwitch = 0x42, kContactId = 0x51, kContactCount = 0x54;
    PHIDP_PREPARSED_DATA Preparsed() { return reinterpret_cast<PHIDP_PREPARSED_DATA>(data_.data()); }

    std::vector<BYTE> data_;
    std::vector<USHORT> fingers_;
    std::vector<USAGE> usages_;
    std::vector<TouchContact> contacts_;
    TouchTracker tracker_;
};

class RawInputSource {
public:
    // Registers what the settings need, and nothing else. Returns false if Windows refuses.
    bool Apply(HWND window, const Settings& s)
    {
        const bool wanted[kKinds] = {s.Enabled && s.Touch.On, s.Enabled && s.Keys.On, s.Enabled && s.Touch.Mouse};
        bool ok = true;
        for (int i = 0; i < kKinds; ++i) {
            if (wanted[i] == active_[i]) continue;
            RAWINPUTDEVICE d = {};
            d.usUsagePage = i == kTouch ? 0x0D : HID_USAGE_PAGE_GENERIC;
            d.usUsage = i == kTouch ? 0x04 : i == kKeyboard ? HID_USAGE_GENERIC_KEYBOARD : HID_USAGE_GENERIC_MOUSE;
            d.dwFlags = wanted[i] ? RIDEV_INPUTSINK | (i == kTouch ? RIDEV_DEVNOTIFY : 0) : RIDEV_REMOVE;
            d.hwndTarget = wanted[i] ? window : nullptr;
            if (RegisterRawInputDevices(&d, 1, sizeof(d))) active_[i] = wanted[i];
            else ok = false;
            if (i == kTouch) touch_.clear();
        }
        return ok;
    }
    void Forget(HANDLE device) { touch_.erase(device); }

    std::optional<Hit> Read(HRAWINPUT input, const Settings& s, double now)
    {
        UINT size = 0;
        if (GetRawInputData(input, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0 || size == 0) return {};
        buffer_.resize(size / sizeof(ULONGLONG) + 1);
        if (GetRawInputData(input, RID_INPUT, buffer_.data(), &size, sizeof(RAWINPUTHEADER)) != size) return {};
        const RAWINPUT& raw = *reinterpret_cast<const RAWINPUT*>(buffer_.data());
        const bool injected = raw.header.hDevice == nullptr;
        if (raw.header.dwType == RIM_TYPEKEYBOARD) {
            const RAWKEYBOARD& k = raw.data.keyboard;
            if (k.VKey == 0xFF || k.MakeCode == KEYBOARD_OVERRUN_MAKE_CODE) return {};  // parts of other keys
            const uint32_t key = k.MakeCode != 0 && k.MakeCode < 0x100 ? k.MakeCode | ((k.Flags & RI_KEY_E0) ? 0x100u : 0u) : 0x200u | (k.VKey & 0xFFu);
            if ((k.Flags & RI_KEY_BREAK) != 0) { keys_.Up(key); return {}; }
            return keys_.Down(key, now) ? gate_.Key(s, injected, now) : std::nullopt;
        }
        if (raw.header.dwType == RIM_TYPEMOUSE) {
            constexpr USHORT kDown = RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN | RI_MOUSE_MIDDLE_BUTTON_DOWN;
            return (raw.data.mouse.usButtonFlags & kDown) != 0 ? gate_.Mouse(s, injected, now) : std::nullopt;
        }
        if (raw.header.dwType != RIM_TYPEHID) return {};
        std::unique_ptr<TouchReader>& reader = touch_[raw.header.hDevice];
        if (!reader) reader = std::make_unique<TouchReader>(raw.header.hDevice);
        const int fresh = reader->Feed(raw.data.hid, now, std::max(s.Touch.IntervalMs / 1000.0, TouchTracker::kBounce));
        bool down = false;
        for (const auto& t : touch_) down = down || (t.second && t.second->Down());
        gate_.Fingers(down, now);
        return fresh > 0 ? gate_.Touch(s, now) : std::nullopt;
    }

private:
    enum { kTouch, kKeyboard, kMouse, kKinds };
    bool active_[kKinds] = {};
    std::vector<ULONGLONG> buffer_;
    std::map<HANDLE, std::unique_ptr<TouchReader>> touch_;
    KeyTracker keys_;
    FeedbackGate gate_;
};

} // namespace motor
} // namespace epi
