// SPDX-License-Identifier: MIT
//
// What a status of the driver means for the user: one state, and how long it still takes.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#include "../ioctl/layout.hxx"
#include "history.hxx"
#include <cmath>

namespace epi {
namespace port {

inline PowerState StateOf(const EPIPORT_STATUS& s)
{
    if ((s.Valid & EPIPORT_VALID_BATTERY) == 0) return PowerState::NoData;
    if ((s.Flags & EPIPORT_FLAG_ONLINE) == 0) return PowerState::OnBattery;     // whatever is switched on
    if ((s.Flags & EPIPORT_FLAG_CHARGE_PAUSED) != 0) return s.Policy.Mode == EPIPORT_CHARGE_BYPASS ? PowerState::Bypass : PowerState::LimitPaused;
    if (s.SocPct >= 100) return PowerState::Full;
    if ((s.Flags & EPIPORT_FLAG_CHARGING) != 0) return PowerState::Charging;
    return PowerState::PluggedIn;
}
// The hottest sensor of a group, or kNoTemperature.
inline int16_t GroupDeciC(const EPIPORT_THERMAL& t, uint32_t group)
{
    return (t.GroupValid >> group & 1) != 0 ? static_cast<int16_t>(std::clamp(t.Group[group], -1000l, 2000l)) : kNoTemperature;
}
inline Sample SampleOf(const EPIPORT_STATUS& s, const EPIPORT_THERMAL& heat, int64_t time)
{
    Sample v;
    v.Time = time;
    v.State = StateOf(s);
    v.Soc = static_cast<uint8_t>(std::min(s.SocPct, 100ul));
    v.Mv = static_cast<uint16_t>(std::min(s.VoltageMv, 65535ul));
    if ((s.Valid & EPIPORT_VALID_RATE) != 0) { v.Mw = s.RateMw; v.Ma = s.CurrentMa; }
    if ((s.Valid & EPIPORT_VALID_TEMP) != 0) v.DeciC = static_cast<int16_t>(std::clamp(s.TempDeciC, -1000l, 2000l));
    v.Cpu = std::max(GroupDeciC(heat, EPIPORT_GROUP_CPU_LITTLE), GroupDeciC(heat, EPIPORT_GROUP_CPU_BIG));
    v.Gpu = GroupDeciC(heat, EPIPORT_GROUP_GPU);
    v.Ddr = GroupDeciC(heat, EPIPORT_GROUP_DDR);
    return v;
}
inline int HealthPct(const EPIPORT_STATUS& s)
{
    if ((s.Valid & EPIPORT_VALID_BATTERY) == 0 || s.DesignMwh == 0) return 0;
    return static_cast<int>((s.FullMwh * 100ull + s.DesignMwh / 2) / s.DesignMwh);
}

enum class Goal { None, Empty, Limit, Full };
struct Estimate {
    Goal To = Goal::None;
    int Minutes = 0;                            // only if To is not None
};

// The power of the last two minutes counts, so one busy second does not move the time much.
class Estimator {
public:
    Estimate Step(const EPIPORT_STATUS& s, double now)
    {
        const PowerState state = StateOf(s);
        const bool useful = (state == PowerState::OnBattery || state == PowerState::Charging) && (s.Valid & EPIPORT_VALID_RATE) != 0;
        if (!useful || state != state_ || now - last_ > 60 || now < last_) {
            state_ = useful ? state : PowerState::NoData;
            began_ = last_ = now;
            average_ = s.RateMw;
            return {};
        }
        // At first a plain average, later one that forgets.
        const double weight = std::min(1.0, std::max((now - last_) / kSmoothSeconds, (now - last_) / std::max(1.0, now - began_)));
        average_ += weight * (s.RateMw - average_);
        last_ = now;
        if (now - began_ < kSettleSeconds) return {};

        double mwh = 0;
        Goal goal = Goal::Empty;
        if (state == PowerState::OnBattery) {
            if (average_ > -kLeastMw) return {};
            mwh = s.RemainingMwh;
        } else {
            if (average_ < kLeastMw) return {};
            const bool limited = s.Policy.Mode == EPIPORT_CHARGE_LIMIT && s.Policy.LimitPct < 100;
            goal = limited ? Goal::Limit : Goal::Full;
            const double full = s.FullMwh, target = full * (limited ? s.Policy.LimitPct : 100) / 100;
            // The charger slows down near the end. How much is a guess: the last fifth counts twice.
            const double knee = full * 0.8, have = s.RemainingMwh;
            mwh = std::max(0.0, std::min(target, knee) - have) + 2 * std::max(0.0, target - std::max(knee, have));
            if (mwh <= 0) return {};
        }
        const double minutes = mwh / std::fabs(average_) * 60;
        if (minutes > kMostMinutes) return {};
        return {goal, Round(minutes)};
    }

private:
    static constexpr double kSmoothSeconds = 120, kSettleSeconds = 15, kLeastMw = 100, kMostMinutes = 99 * 60;
    static int Round(double minutes)
    {
        const int step = minutes > 120 ? 10 : minutes > 30 ? 5 : 1;
        return std::max(1, static_cast<int>(std::lround(minutes / step)) * step);
    }
    PowerState state_ = PowerState::NoData;
    double began_ = 0, last_ = -1e9, average_ = 0;
};

} // namespace port
} // namespace epi
