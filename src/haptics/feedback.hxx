// SPDX-License-Identifier: MIT
//
// From touches, keys and clicks to single hits. No Windows calls; times are in seconds.
//
// Which key it is only serves to tell a repeat from a new press. It is kept as "down since" for
// that key, never stored in order, never written anywhere.
#pragma once
#include "player.hxx"
#include <map>
#include <optional>

namespace epi {
namespace motor {

struct TouchContact { uint32_t Id; bool Tip; };

// Follows the contacts of one touch screen and counts those that are new.
class TouchTracker {
public:
    static constexpr double kBounce = 0.030;            // shorter gaps are the panel, not the finger

    // One report. count: Contact Count, -1 if the device has none. A frame with many contacts may
    // come in several reports: the first one has the count, the others 0.
    int Feed(int count, const TouchContact* contacts, size_t size, double now, double bounce)
    {
        // An end that got lost must not silence this contact for ever.
        if (now - lastReport_ > kForgetSeconds) down_.clear();
        lastReport_ = now;
        if (count < 0) count = static_cast<int>(size);
        else if (count == 0 && left_ > 0) count = left_;
        else seen_.clear();
        int fresh = 0;
        const size_t valid = std::min(size, static_cast<size_t>(count));
        for (size_t i = 0; i < valid; ++i) {
            const uint32_t id = contacts[i].Id;
            seen_[id] = true;
            if (!contacts[i].Tip) { Release(id, now); continue; }
            if (down_.count(id)) continue;
            down_[id] = true;
            // The same finger again at once: the panel lost it for a moment while it was moving.
            const auto end = released_.find(id);
            if (end == released_.end() || now - end->second >= bounce) ++fresh;
        }
        left_ = count - static_cast<int>(valid);
        if (left_ == 0)
            for (auto it = down_.begin(); it != down_.end();) {     // gone without a word
                const uint32_t id = it->first;
                ++it;
                if (!seen_.count(id)) Release(id, now);
            }
        return fresh;
    }
    bool Down() const { return !down_.empty(); }

private:
    static constexpr double kForgetSeconds = 2;
    void Release(uint32_t id, double now) { if (down_.erase(id)) released_[id] = now; }

    std::map<uint32_t, bool> down_, seen_;
    std::map<uint32_t, double> released_;
    double lastReport_ = -1e9;
    int left_ = 0;
};

class KeyTracker {
public:
    // True for a new press, false for auto-repeat.
    bool Down(uint32_t key, double now)
    {
        double& last = Slot(key);
        const bool fresh = now - last > kForgetSeconds;     // the end can get lost, for example at Ctrl+Alt+Del
        last = now;
        return fresh;
    }
    void Up(uint32_t key) { Slot(key) = -1e9; }

private:
    static constexpr double kForgetSeconds = 1.1;           // longer than any pause of auto-repeat
    static constexpr uint32_t kKeys = 1024;
    double& Slot(uint32_t key)
    {
        if (!ready_) { for (double& t : last_) t = -1e9; ready_ = true; }
        return last_[key % kKeys];
    }
    double last_[kKeys];
    bool ready_ = false;
};

// Decides which of the events is felt.
class FeedbackGate {
public:
    // Before anything else with every touch report. down: there are fingers on the screen.
    void Fingers(bool down, double now)
    {
        if (down || fingers_) lastFinger_ = now;
        fingers_ = down;
    }
    std::optional<Hit> Touch(const Settings& s, double now)
    {
        if (!s.Enabled || !s.Touch.On || now - lastPointer_ < s.Touch.IntervalMs / 1000.0) return {};
        return Take(Kind::Pointer, s.Touch.Kind, s.Touch.Strength, now);
    }
    // injected: made by a program and not by a device.
    std::optional<Hit> Mouse(const Settings& s, bool injected, double now)
    {
        if (!s.Enabled || !s.Touch.Mouse || (injected && ByFinger(s, now)) || now - lastPointer_ < s.Touch.IntervalMs / 1000.0) return {};
        return Take(Kind::Pointer, s.Touch.Kind, s.Touch.Strength, now);
    }
    std::optional<Hit> Key(const Settings& s, bool injected, double now)
    {
        if (!s.Enabled || !s.Keys.On || (injected && ByFinger(s, now))) return {};
        return Take(Kind::Key, s.Keys.Kind, s.Keys.Strength, now);
    }

private:
    enum class Kind { Pointer, Key };
    static constexpr double kMergeSeconds = 0.030, kKeySeconds = 0.015, kFingerSeconds = 0.150;

    // The touch keyboard sends its key when the finger leaves or a little later. That tap was
    // already felt when the finger came.
    bool ByFinger(const Settings& s, double now) const { return s.Touch.On && (fingers_ || now - lastFinger_ < kFingerSeconds); }
    std::optional<Hit> Take(Kind kind, Style style, int strength, double now)
    {
        // A touch and a key together are one event. Two fingers or two keys are two.
        if (now - last_ < (kind != lastKind_ ? kMergeSeconds : kind == Kind::Key ? kKeySeconds : 0)) return {};
        last_ = now;
        lastKind_ = kind;
        if (kind == Kind::Pointer) lastPointer_ = now;
        Hit h;
        h.From = Source::Feedback;
        h.Effect = EffectOf(style);
        h.Strength = strength;
        return h;
    }
    bool fingers_ = false;
    Kind lastKind_ = Kind::Pointer;
    double last_ = -1e9, lastPointer_ = -1e9, lastFinger_ = -1e9;
};

} // namespace motor
} // namespace epi
