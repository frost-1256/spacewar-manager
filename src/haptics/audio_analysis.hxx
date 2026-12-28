// SPDX-License-Identifier: MIT
//
// From PCM to onsets and levels. The same analysis as in EpiGlyph Studio (spacewar-glyph), except for
// the search for the last dip: the lights need no more than eight beats a second,
// the motor does. The spectrum is left out. No I/O; the sound comes from audio_capture.hxx.
//
// Five followers (low, mid, snap, high, everything) listen to filters that run sample by sample, so a
// drum is seen in the next frame and does not wait for a spectrum. Each follower
//   - scales itself to its own recent peak, so the volume of the player does not matter,
//   - subtracts its slow average, so what is steady gets dark,
//   - answers a sudden rise (onset) with full scale at once, followed by a short decay.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace epi {
namespace motor {

struct AudioFeatures {                          // all 0..1
    float Kick = 0, Snare = 0, Hat = 0;         // onsets: 1 at the hit, then a decay
    float Low = 0, Mid = 0, High = 0;           // what sticks out of the average of the band
    float Level = 0, Surge = 0;                 // the same two for the whole sound
    float Hold = 0;                             // peak hold of the bar
    float Beat = 0, BigBeat = 0;                // counted beats, and those that are strong kicks
    uint32_t Kicks = 0, Beats = 0;              // counters
    float RmsDb = -120;                         // as it came in, for the display

    // What the bar shows. A gap in the music leaves it completely dark.
    float Bar() const
    {
        const float v = std::max({Level, Kick, 1.7f * (Snare - 0.5f)});  // only clear snares, no hi-hats
        return v < 0.06f ? 0 : v;
    }
};

class AudioAnalyzer {
public:
    // Any thread. Interleaved samples are mixed to mono.
    void Push(const float* samples, uint32_t frames, uint32_t channels, uint32_t rate)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (rate != rate_) SetRate(rate);
        if (rate_ == 0) return;
        for (uint32_t i = 0; i < frames; ++i) {
            float sum = 0;
            if (samples) for (uint32_t c = 0; c < channels; ++c) sum += samples[i * channels + c];
            float x = channels ? sum / static_cast<float>(channels) : 0;
            if (!std::isfinite(x)) x = 0;
            x = std::clamp(x, -8.0f, 8.0f);
            ring_[pos_] = x;
            pos_ = (pos_ + 1) % kSize;
            const float bands[kFollowers] = {low_[1].Run(low_[0].Run(x)), mid_[1].Run(mid_[0].Run(x)), snap_[1].Run(snap_[0].Run(x)), high_[1].Run(high_[0].Run(x)), x};
            for (uint32_t b = 0; b < kFollowers; ++b) sum_[b] += bands[b] * bands[b];
            // Blocks of 5 ms. The loudest since the last frame counts, so that no drum falls
            // between two frames or is thinned out by the silence before it.
            if (++count_ < block_) continue;
            for (uint32_t b = 0; b < kFollowers; ++b) {
                loudest_[b] = std::max(loudest_[b], sum_[b] / static_cast<float>(count_));
                sum_[b] = 0;
            }
            count_ = 0;
        }
        fresh_ = std::min(fresh_ + frames, kSize);
    }
    void Clear()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        std::fill(std::begin(ring_), std::end(ring_), 0.0f);
        SetRate(0);
    }

    // Once per output frame. A loopback client gets no packets while nothing plays; then
    // everything just decays.
    template <class MusicSettings>
    AudioFeatures Analyze(const MusicSettings& s, float dt)
    {
        float now[kFollowers];
        uint32_t rate = 0;
        double power = 0;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            rate = rate_;
            starved_ = fresh_ == 0 ? starved_ + dt : 0;
            fresh_ = 0;
            for (uint32_t b = 0; b < kFollowers; ++b) { now[b] = std::sqrt(loudest_[b]); loudest_[b] = 0; }
            for (uint32_t i = kSize / 2; i < kSize && rate != 0; ++i) { const float v = ring_[(pos_ + i) % kSize]; power += static_cast<double>(v * v); }
        }
        const bool silent = starved_ > 0.1f || rate == 0;
        if (silent) power = 0;
        out_.RmsDb = 10 * std::log10(std::max(static_cast<float>(power) / (kSize / 2), 1e-12f));

        const float gate = FromDb(static_cast<float>(s.GateDb)), gain = FromDb(static_cast<float>(s.GainDb));
        const float punch = static_cast<float>(s.Punch) / 100;
        const bool open = now[kAll] > gate;
        // Without automatic gain: levels of a player at full volume.
        constexpr float kFixed[kFollowers] = {0.25f, 0.18f, 0.08f, 0.06f, 0.35f};
        // High frequencies are weaker in all music, so their floor is lower.
        constexpr float kFloor[kFollowers] = {2.5f, 2.0f, 1.0f, 0.7f, 3.0f};
        // A band far below the whole sound is only the leakage of the others.
        constexpr float kShare[kFollowers] = {0.06f, 0.06f, 0.04f, 0.04f, 0};
        const float whole = std::max(now[kAll], followers_[kAll].Peak);
        float level[kFollowers], hit[kFollowers];
        bool fresh[kFollowers];
        for (uint32_t b = 0; b < kFollowers; ++b) {
            Follower& f = followers_[b];
            const float in = open ? now[b] : 0;
            f.Fast = std::max(in, f.Fast * std::exp(-dt / 0.045f));
            f.Peak = std::max({f.Fast, f.Peak * std::exp(-dt / 2.0f), gate * kFloor[b], whole * kShare[b]});
            const float full = (s.AutoGain ? f.Peak : kFixed[b]) / gain;
            const float base = f.Slow * punch;
            const float contrast = std::clamp((f.Fast - base) / (full * (1 - 0.35f * punch)), 0.0f, 1.0f);
            level[b] = Black(std::pow(contrast, 1 + 1.2f * punch));
            const float flux = std::max(0.0f, f.Fast - 1.15f * f.Slow) / full;
            // Hi-hats reach a little into the snap band. Without the boost they stay small there.
            const float boost = b == kSnap ? 1.2f : 1.2f + 3.0f * punch;
            // In a dense mix a drum is only a small rise. So the rises have an automatic gain of their
            // own: the largest of the last seconds is full scale, unless it is hardly there at all.
            f.Rise = std::max({flux, f.Rise * std::exp(-dt / 2.5f), 0.08f});
            const bool leakage = f.Fast < whole * kShare[b];
            hit[b] = std::min(1.0f, flux * (leakage ? boost : std::max(boost, 1.35f * punch / f.Rise)));
            // In a roll the average stays high, and nothing sticks out of it. What counts there is the
            // climb out of the last dip. Without a dip there is no new drum, only a sound that wavers.
            // Snares and hi-hats end sooner than a kick, whose slow waves must not look like dips.
            f.Quick = std::max(in, f.Quick * std::exp(-dt / (b == kSnap || b == kHigh ? 0.020f : 0.040f)));
            const float climb = f.Quick - f.Valley;
            fresh[b] = climb >= (b == kLow ? 0.40f : 0.28f) * f.Quick;
            if (!leakage) hit[b] = std::max(hit[b], std::clamp((climb / f.Peak - 0.20f) / 0.30f, 0.0f, 1.0f));
            f.Valley += (f.Quick - f.Valley) * (climb < 0 ? 1.0f : 1 - std::exp(-dt / 0.09f));
            f.Slow += (f.Fast - f.Slow) * (1 - std::exp(-dt / 0.45f));
        }

        const float fall = std::exp(-dt * 1000 / static_cast<float>(std::max(s.DecayMs, 1)));
        auto follow = [&](float& state, float target, float keep) {
            state = target > state ? state + (target - state) * (1 - std::exp(-dt * 1000 / std::max(static_cast<float>(s.AttackMs) * 0.5f, 0.1f))) : std::max(target, state * keep);
            if (state < 0.002f) state = 0;
        };
        // An onset jumps up at once, whatever the attack says. Only a rise counts: while a sound
        // goes on, the light already falls.
        auto strike = [&](float& state, uint32_t b, float keep) {
            const float rise = fresh[b] && hit[b] > last_[b] + 0.02f ? hit[b] : 0;
            last_[b] = hit[b];
            state = Black(std::max(state * keep, rise));
            return rise;
        };
        follow(out_.Low, level[kLow], fall);
        follow(out_.Mid, level[kMid], fall);
        follow(out_.High, level[kHigh], fall * fall);     // hi-hats are fast: half the decay
        follow(out_.Level, level[kAll], fall);
        const float kick = strike(out_.Kick, kLow, fall);
        // The body of a snare drowns in pads and voices, its snap above 2 kHz does not.
        const float body = strike(bodyLight_, kMid, fall), snap = strike(snapLight_, kSnap, fall), snare = std::max(body, snap);
        out_.Snare = std::max(bodyLight_, snapLight_);
        (void)strike(out_.Hat, kHigh, fall * fall);
        (void)strike(out_.Surge, kAll, fall);

        // Counted beats: clear hits, not more often than a sixteenth note at 125 bpm.
        sinceKick_ += dt;
        sinceBeat_ += dt;
        out_.Beat *= fall;
        out_.BigBeat *= fall;
        if (kick > 0.6f && sinceKick_ > kBeatGap) {
            ++out_.Kicks;
            sinceKick_ = 0;
        }
        // The rise of a kick can take two or three frames.
        if (kick > 0.85f && sinceKick_ < 0.05f) out_.BigBeat = 1;
        if (std::max(kick, snare) > 0.6f && sinceBeat_ > kBeatGap) {
            ++out_.Beats;
            sinceBeat_ = 0;
            out_.Beat = 1;
        }

        const float bar = out_.Bar();
        if (bar >= out_.Hold) { out_.Hold = bar; held_ = 0; }
        else if ((held_ += dt) > 0.22f) out_.Hold = std::max(bar, out_.Hold - 2.2f * dt);

        return out_;
    }

private:
    enum : uint32_t { kLow, kMid, kSnap, kHigh, kAll, kFollowers };
    static constexpr uint32_t kSize = 2048;
    static constexpr float kBeatGap = 0.12f;

    struct Biquad {
        float B0 = 0, B1 = 0, B2 = 0, A1 = 0, A2 = 0, Z1 = 0, Z2 = 0;
        float Run(float x)
        {
            const float y = B0 * x + Z1;
            Z1 = B1 * x - A1 * y + Z2 + 1e-20f;     // the constant keeps denormal numbers away
            Z2 = B2 * x - A2 * y;
            return y;
        }
        void Set(bool highPass, float hz, float q, float rate)
        {
            const float w = 2 * 3.14159265f * std::min(hz, 0.45f * rate) / rate, c = std::cos(w), alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
            const float side = highPass ? 1 + c : 1 - c;
            *this = {};
            B0 = B2 = side / 2 / a0;
            B1 = (highPass ? -side : side) / a0;
            A1 = -2 * c / a0;
            A2 = (1 - alpha) / a0;
        }
    };
    struct Follower { float Fast = 0, Slow = 0, Peak = 0, Rise = 0, Quick = 0, Valley = 0; };

    static float FromDb(float db) { return std::pow(10.0f, db / 20); }
    // A clear difference between off and on: nothing glows at a few percent.
    static float Black(float v) { return v < 0.04f ? 0.0f : v; }

    void SetRate(uint32_t rate)
    {
        rate_ = rate;
        count_ = 0;
        block_ = std::max(1u, rate / 200);
        for (uint32_t b = 0; b < kFollowers; ++b) sum_[b] = loudest_[b] = 0;
        if (rate == 0) return;
        const float r = static_cast<float>(rate);
        low_[0].Set(false, 140, 0.54f, r);      // two halves of a Butterworth filter of fourth order
        low_[1].Set(false, 140, 1.31f, r);
        mid_[0].Set(true, 350, 0.71f, r);
        mid_[1].Set(false, 3000, 0.71f, r);
        snap_[0].Set(true, 2000, 0.71f, r);
        snap_[1].Set(false, 5000, 0.71f, r);
        high_[0].Set(true, 5500, 0.54f, r);
        high_[1].Set(true, 5500, 1.31f, r);
    }

    std::mutex mutex_;
    float ring_[kSize] = {};
    uint32_t pos_ = 0, fresh_ = 0, rate_ = 0, count_ = 0, block_ = 1;
    Biquad low_[2], mid_[2], snap_[2], high_[2];
    float sum_[kFollowers] = {}, loudest_[kFollowers] = {};     // power
    // From here on: only the thread that calls Analyze().
    Follower followers_[kFollowers];
    float last_[kFollowers] = {};
    float bodyLight_ = 0, snapLight_ = 0, starved_ = 0, sinceKick_ = 1, sinceBeat_ = 1, held_ = 0;
    AudioFeatures out_;
};

} // namespace motor
} // namespace epi
