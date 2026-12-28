// SPDX-License-Identifier: MIT
//
// From the onsets of audio_analysis.hxx to single hits of the motor.
#pragma once
#include "audio_analysis.hxx"
#include "player.hxx"
#include <optional>

namespace epi {
namespace motor {

// What AudioAnalyzer::Analyze() wants to know.
struct AnalyzerSettings {
    int GateDb = -65, GainDb = 0, Punch = 75, AttackMs = 1, DecayMs = 60;
    bool AutoGain = true;
};

class MusicHits {
public:
    static constexpr float kMinGap = 0.033f;            // whatever the settings say

    // Once per frame of the analysis.
    std::optional<Hit> Step(const Settings& s, const AudioFeatures& f, float dt)
    {
        since_ += dt;
        // 0 %: only the clearest drums. 100 %: nearly everything that rises.
        const float needed = 0.92f - 0.62f * static_cast<float>(s.Music.Punch) / 100;
        kick_.Step(f.Kick, needed, kSameKick, dt);
        snap_.Step(std::max(f.Snare, f.Hat * 0.8f), needed, kSameSnap, dt);
        gap_ = std::max(kMinGap, 1.0f / static_cast<float>(std::max(s.Music.MaxRate, 1)));
        if (since_ < gap_ - 0.0005f) return {};
        const float kick = kick_.Held;
        switch (s.Music.Mode) {
        case MusicMode::KickPunch:
            if (kick == 0) return {};
            return Make(s, kick > 0.9f ? EPIHAP_EFFECT_HEAVY : EPIHAP_EFFECT_CLICK, kick, dt);
        case MusicMode::BassPulse:
            if (kick != 0) return Make(s, EPIHAP_EFFECT_THUD, kick, dt);
            // A bass line that goes on keeps pushing, as strong as it is loud.
            if (since_ < kPulseGap || f.Low < 0.6f * needed) return {};
            return Make(s, EPIHAP_EFFECT_CLICK, f.Low * 0.8f, dt);
        default:
            if (kick != 0) return Make(s, EPIHAP_EFFECT_CLICK, kick, dt);
            // A snare is heard a little earlier than the kick below it. The kick is to be felt.
            if (snap_.Held == 0 || snap_.Age < kSnapWait) return {};
            return Make(s, EPIHAP_EFFECT_TICK, snap_.Held, dt);
        }
    }

private:
    static constexpr float kPulseGap = 0.065f, kSnapWait = 0.012f;
    // What rises so soon after a drum belongs to it. One wave of a kick takes 20 ms.
    static constexpr float kSameKick = 0.045f, kSameSnap = 0.025f;
    static constexpr float kKeep = 0.05f;               // how long a drum may wait for its turn
    // The motor needs some periods of 6 ms to come to rest. Close hits have to be short to stay apart.
    static constexpr float kShortBelow = 0.16f, kShortestBelow = 0.075f;

    // The lights of the analysis jump at a hit and then fall. Only the jump counts. It waits here if
    // the last hit was a moment ago.
    struct Onset {
        float Last = 0, Held = 0, Age = 1;      // Age: since it began
        void Step(float now, float needed, float same, float dt)
        {
            Age += dt;
            if (Held != 0 && Age > kKeep) Held = 0;
            if (now > Last + 0.08f && now >= needed) {
                if (Age > same) { Held = now; Age = 0; }
                else if (Held != 0) Held = std::max(Held, now);
            }
            Last = now;
        }
    };

    std::optional<Hit> Make(const Settings& s, unsigned effect, float value, float dt)
    {
        if (since_ < kShortestBelow) effect = EPIHAP_EFFECT_TICK;
        else if (since_ < kShortBelow && effect != EPIHAP_EFFECT_TICK) effect = EPIHAP_EFFECT_CLICK;
        // What is left of the last frame counts for the next hit. Otherwise frames of 10 ms would turn
        // 30 a second into 25.
        const float rest = since_ - gap_;
        since_ = rest > 0 && rest < dt ? rest : 0;
        // Kick and snare together are one drum.
        kick_.Age = snap_.Age = std::min(kick_.Age, snap_.Age);
        kick_.Held = snap_.Held = 0;
        Hit h;
        h.From = Source::Music;
        h.Effect = effect;
        const float v = std::clamp(value, 0.0f, 1.0f);
        h.Strength = std::clamp(static_cast<int>(static_cast<float>(s.Music.Strength) * (0.45f + 0.55f * v) + 0.5f), 1, 100);
        return h;
    }
    float since_ = 1, gap_ = kMinGap;
    Onset kick_, snap_;
};

} // namespace motor
} // namespace epi
