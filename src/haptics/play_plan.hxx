// SPDX-License-Identifier: MIT
//
// What to play, and the limits that protect the motor. No hardware access.
#pragma once
#include "pm8350b.hxx"

namespace epi {
namespace haptics {

inline constexpr uint32_t kDirectMaxMv = 1270;              // qcom,Vrms_mv
inline constexpr uint32_t kDirectMaxMs = 2000;
inline constexpr uint32_t kShortMv = 3600;                  // qcom,wf-vmax-mv of the stock effects
inline constexpr uint32_t kAbsoluteMaxMv = 9150;            // qcom,vmax-mv
inline constexpr uint32_t kBoostedMaxUs = 50000;            // for everything above kShortMv
inline constexpr uint32_t kBoostedRestFactor = 20;          // rest before a boosted pulse, in pulse lengths
inline constexpr uint32_t kShortMaxUs = 500000;
inline constexpr uint32_t kFifoMaxSamples = 256;

// Pattern sample: amplitude (9 bits, two's complement), length code of the hardware.
struct PatternSample { uint16_t Amplitude; uint8_t Period; };
enum PeriodCode : uint8_t { kT = 0, kTDiv2 = 1, kTDiv4 = 2, kTDiv8 = 3, kTx2 = 4, kTx4 = 5, kTx8 = 6, kRate8kHz = 8 };

struct Effect {
    const char* Name;
    PatternSample Samples[8];
    uint32_t VmaxMv;
    bool Brake;
};
#define EPIHAP_STOCK_RAMP {{0x01F, kT}, {0x03F, kT}, {0x05F, kT}, {0x07F, kT}, {0x17F, kT}, {0x15F, kT}, {0x13F, kT}, {0x11F, kT}}
// The order is the interface: EPIHAP_EFFECT_* in epihaptics_ioctl.h.
inline constexpr Effect kEffects[] = {
    {"tick", {{0x0C0, kT}}, 2400, true},
    {"click", {{0x0FF, kT}, {0x0FF, kT}}, 3600, true},
    {"heavy", {{0x0FF, kT}, {0x0FF, kT}, {0x0FF, kT}, {0x0FF, kT}}, 3600, true},
    {"double", {{0x0FF, kT}, {0x0FF, kT}, {0x000, kTx8}, {0x000, kTx4}, {0x0FF, kT}, {0x0FF, kT}}, 3600, true},
    {"thud", {{0x0FF, kT}, {0x0FF, kT}, {0x0C0, kT}, {0x090, kT}, {0x060, kT}, {0x030, kT}}, 3600, false},
    // effect_0..5 of spacewar.dts are the same
    {"dts0", EPIHAP_STOCK_RAMP, 3600, false},
    {"dts1", EPIHAP_STOCK_RAMP, 3600, false},
    {"dts2", EPIHAP_STOCK_RAMP, 3600, false},
    {"dts3", EPIHAP_STOCK_RAMP, 3600, false},
    {"dts4", EPIHAP_STOCK_RAMP, 3600, false},
    {"dts5", EPIHAP_STOCK_RAMP, 3600, false},
};
#undef EPIHAP_STOCK_RAMP
inline constexpr uint32_t kEffectCount = sizeof(kEffects) / sizeof(kEffects[0]);

// 0: not a length that this driver uses.
constexpr uint32_t SampleUs(uint32_t code)
{
    switch (code) {
    case kT: return kLraPeriodUs;
    case kTDiv2: return kLraPeriodUs / 2;
    case kTDiv4: return kLraPeriodUs / 4;
    case kTDiv8: return kLraPeriodUs / 8;
    case kTx2: return kLraPeriodUs * 2;
    case kTx4: return kLraPeriodUs * 4;
    case kTx8: return kLraPeriodUs * 8;
    case kRate8kHz: return 125;
    default: return 0;
    }
}

struct Plan {
    Source Src;
    uint8_t Amplitude;                      // DIRECT_PLAY, 0..255
    uint8_t FifoRate;
    bool Autores;
    bool Brake;
    uint32_t VmaxMv;
    uint32_t DriveUs;                       // PLAY is taken away after this time
    uint32_t FifoCount;
    PatternSample Samples[8];
    int8_t Fifo[kFifoMaxSamples];
};

enum class PlanError : uint32_t { None, Parameter, Voltage, Duration, Cooldown };

// At least one step, otherwise nothing would move.
constexpr uint32_t ScaleMv(uint32_t mv, uint32_t strength)
{
    return mv * strength / 100 < kVmaxStepMv ? kVmaxStepMv : mv * strength / 100;
}

inline PlanError MakeDirect(uint32_t ms, uint32_t strength, Plan* plan)
{
    if (strength < 1 || strength > 100) return PlanError::Parameter;
    if (ms < 1 || ms > kDirectMaxMs) return PlanError::Duration;
    *plan = {};
    plan->Src = kSrcDirect;
    plan->VmaxMv = kDirectMaxMv;
    plan->Amplitude = static_cast<uint8_t>((255 * strength + 99) / 100);
    plan->Autores = true;
    plan->Brake = true;
    plan->DriveUs = ms * 1000;
    return PlanError::None;
}

// vmaxMv 0: the voltage of the preset. strength scales the voltage.
inline PlanError MakeEffect(uint32_t effect, uint32_t strength, uint32_t vmaxMv, Plan* plan)
{
    if (effect >= kEffectCount || strength < 1 || strength > 100) return PlanError::Parameter;
    if (vmaxMv > kAbsoluteMaxMv) return PlanError::Voltage;
    const Effect& e = kEffects[effect];
    *plan = {};
    plan->Src = kSrcPattern1;
    plan->Brake = e.Brake;
    plan->VmaxMv = ScaleMv(vmaxMv != 0 ? vmaxMv : e.VmaxMv, strength);
    uint32_t us = 0;
    for (uint32_t i = 0; i < 8; ++i) {
        plan->Samples[i] = e.Samples[i];
        us += SampleUs(e.Samples[i].Period);
        if (e.Samples[i].Amplitude != 0) plan->DriveUs = us;
    }
    return PlanError::None;
}

inline PlanError MakeFifo(const int8_t* samples, uint32_t count, uint32_t rate, uint32_t vmaxMv, uint32_t strength, Plan* plan)
{
    if (count < 1 || count > kFifoMaxSamples || strength < 1 || strength > 100) return PlanError::Parameter;
    if (rate > kTDiv8 && rate != kRate8kHz) return PlanError::Parameter;
    if (vmaxMv > kAbsoluteMaxMv) return PlanError::Voltage;
    *plan = {};
    plan->Src = kSrcFifo;
    plan->FifoRate = static_cast<uint8_t>(rate);
    plan->VmaxMv = ScaleMv(vmaxMv != 0 ? vmaxMv : kShortMv, strength);
    plan->FifoCount = count;
    for (uint32_t i = 0; i < count; ++i) plan->Fifo[i] = samples[i];
    plan->DriveUs = count * SampleUs(rate);
    return PlanError::None;
}

// Checked once more for every plan, whoever made it.
inline PlanError CheckLimits(const Plan& plan)
{
    if (plan.DriveUs == 0) return PlanError::Duration;
    if (plan.Src == kSrcDirect) {
        if (plan.VmaxMv > kDirectMaxMv) return PlanError::Voltage;
        return plan.DriveUs <= kDirectMaxMs * 1000 ? PlanError::None : PlanError::Duration;
    }
    if (plan.VmaxMv > kAbsoluteMaxMv) return PlanError::Voltage;
    return plan.DriveUs <= (plan.VmaxMv > kShortMv ? kBoostedMaxUs : kShortMaxUs) ? PlanError::None : PlanError::Duration;
}

// Heat of the coil as a leaky bucket in mV^2 * us. It leaks at the rated voltage, so DIRECT_PLAY is
// never held up. The amplitudes count as if they were constant, which is on the safe side for a sine.
class DutyGuard {
public:
    static constexpr uint64_t kLeakPerUs = static_cast<uint64_t>(kDirectMaxMv) * kDirectMaxMv;
    static constexpr uint64_t kCapacity = static_cast<uint64_t>(kAbsoluteMaxMv) * kAbsoluteMaxMv * kBoostedMaxUs;

    static uint64_t Heat(const Plan& plan)
    {
        const uint64_t square = static_cast<uint64_t>(plan.VmaxMv) * plan.VmaxMv;
        uint64_t sum = 0;                                   // amplitude^2 * us
        uint64_t full = 255 * 255;
        if (plan.Src == kSrcDirect) {
            sum = static_cast<uint64_t>(plan.Amplitude) * plan.Amplitude * plan.DriveUs;
        } else if (plan.Src == kSrcPattern1) {
            for (const PatternSample& s : plan.Samples) {
                const uint64_t a = s.Amplitude <= 0xFF ? s.Amplitude : 0x200u - s.Amplitude;
                sum += a * a * SampleUs(s.Period);
            }
        } else {
            full = 128 * 128;
            for (uint32_t i = 0; i < plan.FifoCount; ++i) {
                const int32_t a = plan.Fifo[i];
                sum += static_cast<uint64_t>(a * a) * SampleUs(plan.FifoRate);
            }
        }
        return square * (sum / full);
    }

    // Returns the time to wait, 0: go.
    uint64_t WaitUs(const Plan& plan, uint64_t now) const
    {
        const uint64_t rest = plan.VmaxMv > kShortMv ? static_cast<uint64_t>(plan.DriveUs) * kBoostedRestFactor : 0;
        const uint64_t idle = now > lastEnd_ ? now - lastEnd_ : 0;
        const uint64_t restLeft = used_ && idle < rest ? rest - idle : 0;
        const uint64_t level = LevelAt(now), heat = Heat(plan);
        const uint64_t own = kLeakPerUs * plan.DriveUs;     // leaks away while it plays
        const uint64_t net = heat > own ? heat - own : 0;
        // Too much even for a cold coil: never.
        if (net > kCapacity) return ~0ull;
        const uint64_t coolLeft = net != 0 && level + net > kCapacity ? (level + net - kCapacity + kLeakPerUs - 1) / kLeakPerUs : 0;
        return restLeft > coolLeft ? restLeft : coolLeft;
    }
    // How full the bucket is, 0..100 and more.
    uint32_t Percent(uint64_t now) const { return static_cast<uint32_t>(LevelAt(now) / (kCapacity / 100)); }
    void Charge(const Plan& plan, uint64_t now)
    {
        level_ = LevelAt(now) + Heat(plan);
        when_ = now;
        used_ = true;
        lastEnd_ = now + plan.DriveUs;
    }

private:
    uint64_t LevelAt(uint64_t now) const
    {
        const uint64_t elapsed = now - when_;
        return elapsed >= level_ / kLeakPerUs + 1 ? 0 : level_ - elapsed * kLeakPerUs;
    }
    uint64_t level_ = 0, when_ = 0, lastEnd_ = 0;
    bool used_ = false;
};

} // namespace haptics
} // namespace epi
