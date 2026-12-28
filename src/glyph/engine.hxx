// SPDX-License-Identifier: MIT
//
// Turns the settings, the time, the battery and the sound into 18 PWM levels.
#pragma once
#include "audio_analysis.hxx"
#include "settings.hxx"
#include <cmath>

namespace epi {
namespace led {

struct PowerInfo {
    int Percent = -1;                           // -1: unknown
    bool Charging = false;
};

// Lamps of the ring, clockwise from the top right, and the place of every channel in an effect.
inline constexpr uint32_t kRingClockwise[4] = {2, 5, 4, 3};

class Engine {
public:
    // Transport of the sequencer. While it does not play, the step Position is shown.
    bool Playing = false;
    uint32_t Step() const { return static_cast<uint32_t>(position_); }
    void Seek(uint32_t step) { position_ = step; }

    Levels Render(const Settings& s, float dt, const PowerInfo& power, const AudioFeatures& audio)
    {
        value_.fill(0);
        time_ += dt;
        if (s.ActiveMode != Mode::Music || !s.Music.BatteryWhenSilent) silence_ = kSilentSeconds;
        if (!s.On) return Levels{};
        bool exact = false;
        switch (s.ActiveMode) {
        case Mode::Manual: for (uint32_t i = 0; i < kChannels; ++i) value_[i] = s.Manual[i] / kFull; break;
        case Mode::Raw: return s.Raw.Level;
        case Mode::Effect: RenderEffect(s, dt); break;
        case Mode::Battery: RenderBattery(s, power); break;
        case Mode::Music:
            if (s.Music.BatteryWhenSilent) {
                if (audio.GateOpen || audio.RmsDb > static_cast<float>(s.Music.GateDb))
                    silence_ = 0;
                else
                    silence_ = std::min(kSilentSeconds, silence_ + dt);
                if (silence_ >= kSilentSeconds) {
                    RenderBattery(s, power);
                    break;
                }
            }
            RenderMusic(s, audio);
            break;
        case Mode::Sequence: RenderSequence(s, dt); exact = s.Seq.Exact; break;
        default: break;
        }
        Levels out;
        for (uint32_t i = 0; i < kChannels; ++i) out[i] = ToPwm(value_[i], s, exact);
        return out;
    }

    // From 0..1 to the PWM level. Anything above zero stays visible.
    static uint16_t ToPwm(double value, const Settings& s, bool exact)
    {
        value = std::clamp(value, 0.0, 1.0);
        if (!exact) {
            value *= s.Master / 100.0;
            if (s.Gamma) value = std::pow(value, 2.2);
        }
        if (value <= 0) return 0;
        return static_cast<uint16_t>(std::max(1.0, std::floor(value * kFull + 0.5)));
    }

private:
    static constexpr double kSilentSeconds = 1.8;
    double silence_ = kSilentSeconds;  // Entering Music with no input shows the gauge immediately.
    static constexpr double kFull = glyph::kMaxLevel;
    static constexpr double kPi = 3.14159265358979;

    static double Frac(double v) { return v - std::floor(v); }
    static double Hash(uint32_t a, uint32_t b)  // 0..1
    {
        uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u;
        h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
        h = (h ^ (h >> 12)) * 0x297A2D39u;
        return (h ^ (h >> 15)) / 4294967296.0;
    }
    static double Smooth(double phase) { return 0.5 - 0.5 * std::cos(2 * kPi * phase); }
    static double Lerp(double a, double b, double t) { return a + (b - a) * t; }
    double& Lamp(uint32_t lamp) { return value_[glyph::kLampMap[lamp].Channel]; }

    // Calls f(channel, order, height): order counts the lamps along the back from the camera
    // to the dot, height is 0 at the top and 1 at the bottom. The red light comes last.
    template <class F> static void ForEach(F f)
    {
        constexpr uint32_t kOrder[] = {0, 1, 3, 2, 4, 5, 14, 13, 12, 11, 10, 9, 8, 7, 6};
        for (uint32_t i = 0; i < glyph::kLamps; ++i) f(glyph::kLampMap[kOrder[i]].Channel, i, glyph::kLampMap[kOrder[i]].Y / static_cast<double>(glyph::kDeviceHeightUm));
        f(glyph::kChannelRed, glyph::kLamps, 0.17);
    }

    void RenderEffect(const Settings& s, float dt)
    {
        const auto& fx = s.Fx;
        phase_ += dt * fx.Speed * (fx.Reverse ? -1 : 1);    // summed up, so that a new speed does not jump
        const double p = phase_, spread = fx.Spread / 100.0;
        switch (fx.Kind) {
        case Effect::Breathing:
            ForEach([&](uint32_t ch, uint32_t order, double) { value_[ch] = Smooth(Frac(p - spread * order / 16)); });
            break;
        case Effect::Spinner: {
            // A head with a tail; a segment fades in while the head comes near.
            const double tail = 0.3 + 0.65 * spread;
            for (uint32_t k = 0; k < 4; ++k) {
                const double behind = Frac((p - k / 4.0) * (fx.Reverse ? -1 : 1));
                Lamp(kRingClockwise[k]) = std::max(std::max(0.0, 1 - behind / tail), behind > 0.85 ? (behind - 0.85) / 0.15 : 0.0);
            }
            break;
        }
        case Effect::Wave:
            ForEach([&](uint32_t ch, uint32_t, double height) { value_[ch] = std::pow(Smooth(Frac(p - height * (0.4 + 1.6 * spread))), 2); });
            break;
        case Effect::Bounce: {
            const double way = Frac(p), head = 7 * (way < 0.5 ? 2 * way : 2 - 2 * way), width = 1.2 + 4 * spread;
            for (uint32_t i = 0; i < glyph::kBarLamps; ++i) Lamp(glyph::kLampBar + i) = std::max(0.0, 1 - std::fabs(i - head) / width);
            Lamp(glyph::kLampDot) = std::max(0.0, 1 - head);
            break;
        }
        case Effect::Strobe:
            ForEach([&](uint32_t ch, uint32_t order, double) { value_[ch] = Frac(p - spread * order / 16) < 0.3 ? 1 : 0; });
            break;
        case Effect::Pulse:
            ForEach([&](uint32_t ch, uint32_t order, double) {
                const double x = Frac(p - spread * order / 16);
                value_[ch] = x < 0.06 ? x / 0.06 : std::exp(-5 * (x - 0.06)) * (1 - x) / 0.94;
            });
            break;
        case Effect::Twinkle:
            ForEach([&](uint32_t ch, uint32_t, double) {
                const double own = p * (0.7 + 0.6 * Hash(ch, 1)) + Hash(ch, 2);
                const uint32_t cycle = static_cast<uint32_t>(static_cast<int64_t>(std::floor(own)));
                value_[ch] = Hash(ch + 100, cycle) < 0.3 + 0.6 * spread ? std::pow(std::sin(kPi * Frac(own)), 2) : 0;
            });
            break;
        default: break;
        }
        ToRange(fx.Min / 100.0, fx.Max / 100.0, fx.Mask);
    }
    void ToRange(double lo, double hi, uint32_t mask)
    {
        for (uint32_t i = 0; i < kChannels; ++i) value_[i] = (mask >> i) & 1 ? Lerp(lo, hi, value_[i]) : 0;
    }

    void RenderBattery(const Settings& s, const PowerInfo& power)
    {
        if (power.Percent < 0) return;
        const double full = s.Battery.Level / 100.0, pulse = 0.15 + 0.85 * Smooth(Frac(time_ / 2.4));
        for (uint32_t i = 0; i < glyph::kBarLamps; ++i)
            Lamp(glyph::kLampBar + i) = full * std::clamp(power.Percent * glyph::kBarLamps / 100.0 - i, 0.0, 1.0);
        if (power.Charging) {
            if (s.Battery.PulseDot) Lamp(glyph::kLampDot) = full * pulse;
            if (s.Battery.PulseRing) for (uint32_t i = 0; i < 4; ++i) Lamp(glyph::kLampRing + i) = full * pulse;
        } else if (s.Battery.LowRed && power.Percent <= 15) {
            value_[glyph::kChannelRed] = full * (Frac(time_ / 2) < 0.15 ? 1 : 0);
        }
    }

    void RenderMusic(const Settings& s, const AudioFeatures& a)
    {
        const auto& m = s.Music;
        auto bar = [&] {
            const double level = a.Bar() * 8.0;
            for (uint32_t i = 0; i < glyph::kBarLamps; ++i) Lamp(glyph::kLampBar + i) = std::clamp(level - i, 0.0, 1.0);
            if (m.PeakHold && a.Hold > 0.06f) Lamp(glyph::kLampBar + std::min(7u, static_cast<uint32_t>(a.Hold * 8))) = 1;
        };
        auto ring = [&](double value) { for (uint32_t i = 0; i < 4; ++i) Lamp(glyph::kLampRing + i) = value; };
        switch (m.Style) {
        case MusicStyle::HyperSplit: {
            // All arcs hit together. One of them, the next with every kick, stays on longer, and
            // the one across goes off first: the ring turns with the beat.
            constexpr double kFall[4] = {0.45, 1.0, 1.7, 1.0};
            for (uint32_t i = 0; i < 4; ++i)
                Lamp(kRingClockwise[(a.Kicks + i) % 4]) = std::max(std::pow(a.Kick, kFall[i]), 0.7 * a.Low);
            Lamp(glyph::kLampCamera) = Lamp(glyph::kLampDiagonal) = std::max(a.Snare, a.Mid);
            Lamp(glyph::kLampDot) = std::max(a.Hat, a.High);
            if (m.SpectrumBar) for (uint32_t i = 0; i < kBands; ++i) Lamp(glyph::kLampBar + i) = a.Bands[i];
            else bar();
            break;
        }
        case MusicStyle::VuBeat:
            bar();
            ring(a.Kick);
            Lamp(glyph::kLampCamera) = Lamp(glyph::kLampDiagonal) = std::max(a.Beat, a.Snare);
            Lamp(glyph::kLampDot) = a.Hat;
            break;
        case MusicStyle::WholeStrobe: {
            const double all = std::max({a.Beat, a.Surge, a.Kick});
            for (uint32_t i = 0; i < glyph::kLamps; ++i) Lamp(i) = all;
            break;
        }
        default: RenderWaves(s, a); break;
        }
        ToRange(m.Floor / 100.0, m.Max / 100.0, m.Mask & glyph::kMaskWhite);
        if (m.RedBeat) value_[glyph::kChannelRed] = a.BigBeat * m.Max / 100.0;
    }
    // Every beat sends a pulse from the dot up the bar, through the ring, to the camera.
    void RenderWaves(const Settings& s, const AudioFeatures& a)
    {
        constexpr double kTravel = 0.32;        // seconds from the dot to the camera
        if (a.Beats != beats_) { waves_[nextWave_] = time_; nextWave_ = (nextWave_ + 1) % kWaves; }
        beats_ = a.Beats;
        const double tail = std::max(0.03, s.Music.DecayMs / 1000.0);
        for (const double start : waves_) {
            const double age = time_ - start;
            if (age < 0 || age > kTravel + 8 * tail) continue;
            for (uint32_t i = 0; i < glyph::kLamps; ++i) {
                const double place = i == glyph::kLampDot ? 0.0 : i >= glyph::kLampBar ? 0.07 + 0.055 * (i - glyph::kLampBar)
                                   : i == 4 || i == 5 ? 0.6 : i == 2 || i == 3 ? 0.8 : 1.0;
                const double since = age - place * kTravel;
                // Half lit just before the head arrives, and full for at least one frame.
                const double light = since >= 0.02 ? std::exp(-(since - 0.02) / tail) : since >= 0 ? 1.0 : since > -0.02 ? 0.5 : 0.0;
                if (light > 0.02) Lamp(i) = std::max(Lamp(i), light);
            }
        }
    }

    void RenderSequence(const Settings& s, float dt)
    {
        const auto& steps = s.Seq.Steps;
        if (steps.empty()) return;
        const double count = static_cast<double>(steps.size());
        if (Playing) position_ += dt * 1000.0 / s.Seq.StepMs;
        if (position_ >= count) {
            if (Playing && s.Seq.Loop) position_ = std::fmod(position_, count);
            else { position_ = count - 1; Playing = false; }
        }
        const uint32_t step = Step();
        const double t = Playing && s.Seq.Smooth ? position_ - step : 0;
        const Levels& a = steps[step];
        const Levels& b = step + 1 < steps.size() ? steps[step + 1] : s.Seq.Loop ? steps[0] : a;
        for (uint32_t i = 0; i < kChannels; ++i) value_[i] = Lerp(a[i], b[i], t) / kFull;
    }

    std::array<double, kChannels> value_ = {};
    double phase_ = 0, time_ = 0, position_ = 0;
    static constexpr uint32_t kWaves = 6;
    double waves_[kWaves] = {-100, -100, -100, -100, -100, -100};
    uint32_t nextWave_ = 0, beats_ = 0;
};

} // namespace led
} // namespace epi
