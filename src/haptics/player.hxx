// SPDX-License-Identifier: MIT
//
// The way of a hit to the driver: one place for the next hit, and the rules for who may use it.
// Without Windows calls, so that studio_test can drive it with a simulated driver.
#pragma once
#include "settings.hxx"
#include "play_plan.hxx"

namespace epi {
namespace motor {

enum class Source { Music, Feedback, Tester };          // a later one goes first
struct Hit {
    enum class Kind { Effect, Buzz, Stop };
    Kind What = Kind::Effect;
    Source From = Source::Tester;
    unsigned Effect = 0;                                // EPIHAP_EFFECT_*
    unsigned Ms = 0;                                    // Buzz
    int Strength = 100;
    double At = 0;
};

enum class DevResult { Ok, Busy, Denied, Failed, Gone };
struct DevStatus {
    bool Playing = false;
    uint32_t Blocked = 0, Plays = 0, Fault = 0, LastError = 0, BusErrors = 0, WatchdogStops = 0;
};
class IDevice {
public:
    virtual ~IDevice() = default;
    virtual bool Open() = 0;                            // true if it is or was already open
    virtual void Close() = 0;
    virtual DevResult Status(DevStatus* status) = 0;
    virtual DevResult Send(const Hit& hit) = 0;
};

// Holds the hit that waits. There is never a queue: old feedback is worse than none.
class Mailbox {
public:
    void Put(const Hit& hit)
    {
        if (full_ && hit.From < hit_.From && hit.What != Hit::Kind::Stop) return;
        hit_ = hit;
        full_ = true;
    }
    bool Full() const { return full_; }
    bool Take(Hit* hit)
    {
        if (!full_) return false;
        *hit = hit_;
        full_ = false;
        return true;
    }

private:
    Hit hit_;
    bool full_ = false;
};

struct Snapshot {
    bool Connected = false;
    DevResult LastResult = DevResult::Ok;
    DevStatus Status;
    uint32_t Hits = 0, Skipped = 0;                     // of this program
    int LastStrength = 0;
    uint32_t Heat = 0;                                  // percent
};

class Player {
public:
    explicit Player(IDevice& device) : device_(device) {}

    // Every now and then, also without a hit. poll: somebody looks at the status.
    void Idle(bool poll, double now)
    {
        if (!Connect(now) || !poll || now - polled_ < kPollSeconds) return;
        polled_ = now;
        const DevResult result = device_.Status(&state_.Status);
        if (result == DevResult::Gone) Lost(now);
    }

    void Play(Hit hit, double now)
    {
        const bool tester = hit.From == Source::Tester;
        if (tester) openedAt_ = -1e9;                   // somebody waits for it: try now
        if (!Connect(now)) return;
        if (!tester && (now - hit.At > kStaleSeconds || now < pausedUntil_)) { ++state_.Skipped; return; }
        if (hit.What == Hit::Kind::Stop) { Note(device_.Send(hit), now); polled_ = -1e9; return; }

        haptics::Plan plan;
        const uint32_t strength = static_cast<uint32_t>(std::clamp(hit.Strength, 1, 100));
        const haptics::PlanError error = hit.What == Hit::Kind::Buzz ? haptics::MakeDirect(hit.Ms, strength, &plan) : haptics::MakeEffect(hit.Effect, strength, 0, &plan);
        if (error != haptics::PlanError::None) return;
        const uint64_t us = static_cast<uint64_t>(std::max(now, 0.0) * 1e6);
        if (hit.From == Source::Music && now - lastFeedback_ < kFeedbackSeconds) { ++state_.Skipped; return; }     // fingers go first
        if (!tester && !Ease(&hit, &plan, us)) { ++state_.Skipped; return; }
        const DevResult result = device_.Send(hit);
        polled_ = -1e9;
        if (!Note(result, now)) { ++state_.Skipped; return; }
        duty_.Charge(plan, us);
        if (hit.From != Source::Music) lastFeedback_ = now;
        ++state_.Hits;
        state_.LastStrength = hit.Strength;
    }

    Snapshot State(double now)
    {
        state_.Heat = duty_.Percent(static_cast<uint64_t>(std::max(now, 0.0) * 1e6));
        return state_;
    }
    bool Connected() const { return state_.Connected; }
    // Look for the driver with the next Idle().
    void Retry() { openedAt_ = -1e9; }

private:
    static constexpr double kReopenSeconds = 2, kPollSeconds = 0.25, kStaleSeconds = 0.08, kFeedbackSeconds = 0.04;
    static constexpr uint32_t kMusicHeat = 85, kMusicMild = 55;    // percent of what the driver allows

    // The motor gets warm: the music takes a shorter effect and gets weaker bit by bit, so that a fast
    // passage settles at what the budget can bear, instead of breaking off or jumping between strong
    // and weak. The last part of the budget is for the fingers. If a hit still does not fit, a lighter
    // one does: a weak tick costs less than what leaks away while it plays.
    bool Ease(Hit* hit, haptics::Plan* plan, uint64_t us) const
    {
        const bool music = hit->From == Source::Music;
        const uint32_t heat = duty_.Percent(us), limit = music ? kMusicHeat : 100;
        if (music && heat > kMusicMild) {
            if (hit->Effect == EPIHAP_EFFECT_HEAVY || hit->Effect == EPIHAP_EFFECT_THUD) hit->Effect = EPIHAP_EFFECT_CLICK;
            const int over = static_cast<int>(std::min(heat, kMusicHeat) - kMusicMild);
            hit->Strength -= hit->Strength * over / (2 * static_cast<int>(kMusicHeat - kMusicMild));     // down to a half
            if (!Make(hit, plan)) return false;
        }
        if (Fits(*plan, us, heat, limit)) return true;
        if (hit->What != Hit::Kind::Effect) return false;
        const int wanted = hit->Strength;
        for (const int percent : {100, 80, 65, 50, 35, 20}) {
            for (const unsigned effect : {EPIHAP_EFFECT_CLICK, EPIHAP_EFFECT_TICK}) {
                if (hit->Effect == EPIHAP_EFFECT_TICK && effect != EPIHAP_EFFECT_TICK) continue;
                Hit lighter = *hit;
                lighter.Effect = effect;
                lighter.Strength = wanted * percent / 100;
                if (!Make(&lighter, plan) || !Fits(*plan, us, heat, limit)) continue;
                *hit = lighter;
                return true;
            }
        }
        return false;
    }
    static bool Make(Hit* hit, haptics::Plan* plan)
    {
        hit->Strength = std::max(1, hit->Strength);
        return haptics::MakeEffect(hit->Effect, static_cast<uint32_t>(hit->Strength), 0, plan) == haptics::PlanError::None;
    }
    bool Fits(const haptics::Plan& plan, uint64_t us, uint32_t heat, uint32_t limit) const
    {
        if (duty_.WaitUs(plan, us) != 0) return false;
        const uint64_t cost = haptics::DutyGuard::Heat(plan), leak = haptics::DutyGuard::kLeakPerUs * plan.DriveUs;
        return cost <= leak || heat + (cost - leak) * 100 / haptics::DutyGuard::kCapacity < limit;
    }

    bool Connect(double now)
    {
        if (state_.Connected) return true;
        if (now - openedAt_ < kReopenSeconds) return false;
        openedAt_ = now;
        state_.Connected = device_.Open();
        polled_ = -1e9;
        return state_.Connected;
    }
    bool Note(DevResult result, double now)
    {
        state_.LastResult = result;
        if (result == DevResult::Busy) pausedUntil_ = now + 0.2;
        // Each refused play makes the driver check the hardware again, so ask rarely.
        if (result == DevResult::Denied || result == DevResult::Failed) pausedUntil_ = now + 5;
        if (result == DevResult::Ok) pausedUntil_ = -1e9;
        if (result == DevResult::Gone) Lost(now);
        return result == DevResult::Ok;
    }
    void Lost(double now)
    {
        device_.Close();
        state_.Connected = false;
        state_.LastResult = DevResult::Gone;
        openedAt_ = now;
    }

    IDevice& device_;
    haptics::DutyGuard duty_;                           // the same rule as in the driver, so it is rarely asked in vain
    Snapshot state_;
    double openedAt_ = -1e9, polled_ = -1e9, pausedUntil_ = -1e9, lastFeedback_ = -1e9;
};

} // namespace motor
} // namespace epi
