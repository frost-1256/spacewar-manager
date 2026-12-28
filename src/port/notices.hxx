// SPDX-License-Identifier: MIT
//
// Battery share: which notification is due, and all texts about its reasons. No windows.
#pragma once
#include "controller.hxx"
#include <string>

namespace epi {
namespace port {

struct Notice {
    enum class Kind { None, ShareOn, ShareStopped };
    Kind What = Kind::None;
    uint32_t Reason = EPIPORT_REVERSE_NONE;     // of ShareStopped
};

// Compares each answer of the driver with the one before.
class Notifier {
public:
    Notice Step(const Snapshot& s)
    {
        if (!s.Connected || s.Polls == 0) {     // a new driver begins at 0 again
            known_ = false;
            return {};
        }
        const bool on = (s.Status.Flags & EPIPORT_FLAG_REVERSE) != 0;
        const uint32_t stops = s.Status.ReverseStops;
        // The first answer: what has happened before is no news, but the warning is worth it.
        const bool started = on && (!known_ || !on_ || stops != stops_), stopped = known_ && !on && stops > stops_;
        known_ = true;
        on_ = on;
        stops_ = stops;
        if (stopped) return {Notice::Kind::ShareStopped, s.Status.LastReverseStop};
        return {started ? Notice::Kind::ShareOn : Notice::Kind::None, EPIPORT_REVERSE_NONE};
    }

private:
    bool known_ = false, on_ = false;
    uint32_t stops_ = 0;
};

// Why it was switched off. Empty: nothing worth telling
inline const wchar_t* StopReason(uint32_t reason, bool japanese)
{
    switch (reason) {
    case EPIPORT_REVERSE_LOW_BATTERY: return japanese ? L"電池残量が少なくなりました" : L"Low battery";
    case EPIPORT_REVERSE_HOT_BATTERY: return japanese ? L"電池の温度が高くなりました" : L"High battery temperature";
    case EPIPORT_REVERSE_HOT_SOC: return japanese ? L"本体の温度が高くなりました" : L"High temperature of the phone";
    case EPIPORT_REVERSE_NO_DATA: return japanese ? L"電池や温度の情報を読めなくなりました" : L"Battery or temperature could not be read";
    case EPIPORT_REVERSE_FIRMWARE: return japanese ? L"ファームウェアが停止しました" : L"Ended by the firmware";
    case EPIPORT_REVERSE_USB: return japanese ? L"USB電源が接続されました" : L"USB power connected";
    case EPIPORT_REVERSE_WIRELESS: return japanese ? L"ワイヤレス充電器を検出しました" : L"Wireless charger detected";
    case EPIPORT_REVERSE_FLASH: return japanese ? L"背面ライト点灯中" : L"Rear flashlight is on";
    case EPIPORT_REVERSE_SUSPEND: return japanese ? L"スリープしました" : L"The phone went to sleep";
    default: return L"";
    }
}
// What has to change before it can be switched on
inline const wchar_t* BlockerHint(uint32_t reason, bool japanese)
{
    switch (reason) {
    case EPIPORT_REVERSE_LOW_BATTERY: return japanese ? L"電池が25%・3650 mV以上になると使えます" : L"Needs at least 25% and 3650 mV";
    case EPIPORT_REVERSE_HOT_BATTERY: return japanese ? L"電池が45 \u00B0C以下に冷えると使えます" : L"Available when the battery is at 45 \u00B0C or below";
    case EPIPORT_REVERSE_HOT_SOC: return japanese ? L"本体(SoC)が85 \u00B0C以下に冷えると使えます" : L"Available when the SoC is at 85 \u00B0C or below";
    case EPIPORT_REVERSE_NO_DATA: return japanese ? L"必要な情報を読めないため、今は使えません" : L"Not available: a value that is needed cannot be read";
    case EPIPORT_REVERSE_USB: return japanese ? L"USB 充電器を抜くと使えます" : L"Unplug USB charger to use Battery Share";
    case EPIPORT_REVERSE_WIRELESS: return japanese ? L"ワイヤレス充電器から外すと使えます" : L"Take the phone off the wireless charger to use Battery Share";
    case EPIPORT_REVERSE_FLASH: return japanese ? L"背面ライト点灯中" : L"Rear flashlight is on";
    default: return L"";
    }
}
inline const wchar_t* ShareWarning(bool japanese)
{
    return japanese ? L"USB-PD 充電器を挿す前に OFF にしてください（同時接続で電源が落ちるおそれ）" : L"Turn OFF before plugging in a USB-PD charger (can cause sudden power-off)";
}
inline std::wstring NoticeTitle(const Notice& n, bool japanese)
{
    if (n.What == Notice::Kind::ShareOn) return japanese ? L"バッテリーシェア ON" : L"Battery Share is ON";
    return japanese ? L"バッテリーシェアを自動停止しました" : L"Battery Share was stopped";
}
inline std::wstring NoticeText(const Notice& n, bool japanese)
{
    if (n.What == Notice::Kind::ShareOn) return ShareWarning(japanese);
    const std::wstring reason = StopReason(n.Reason, japanese);
    return reason.empty() ? NoticeTitle(n, japanese) : (japanese ? L"理由: " : L"Reason: ") + reason;
}

} // namespace port
} // namespace epi
