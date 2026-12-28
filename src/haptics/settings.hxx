// SPDX-License-Identifier: MIT
//
// Everything the user can set, and its JSON form. One function lists all fields for reading
// and writing, so the two cannot differ. Reading clamps every number and skips what is missing.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#include "../ioctl/layout.hxx"
#include "../common/fields.hxx"
#include <algorithm>
#include <iterator>
#include <string>

namespace epi {
namespace motor {

enum class Style { Tick, Click, Thud, Count };
enum class MusicMode { KickPunch, BassPulse, BeatSnap, Count };
inline constexpr const char* kStyleNames[] = {"tick", "click", "thud"};
inline constexpr const char* kMusicNames[] = {"kickPunch", "bassPulse", "beatSnap"};
static_assert(std::size(kStyleNames) == static_cast<size_t>(Style::Count) && std::size(kMusicNames) == static_cast<size_t>(MusicMode::Count), "names");
constexpr unsigned EffectOf(Style s) { return s == Style::Tick ? EPIHAP_EFFECT_TICK : s == Style::Click ? EPIHAP_EFFECT_CLICK : EPIHAP_EFFECT_THUD; }

struct Settings {
    bool Enabled = true;                        // everything that plays in the background
    struct { bool On = true; int Strength = 60; Style Kind = Style::Tick; int IntervalMs = 25; bool Mouse = false; } Touch;
    struct { bool On = true; int Strength = 50; Style Kind = Style::Tick; } Keys;
    struct { bool On = false; int Strength = 80; int Punch = 60; int MaxRate = 25; MusicMode Mode = MusicMode::KickPunch; } Music;
    struct { int Strength = 100; } Tester;
};

template <class V, class S>
void Fields(V& v, S& s)
{
    v.Flag("enabled", s.Enabled);
    v.Group("touch", [&](auto& g) {
        g.Flag("on", s.Touch.On); g.Int("strength", s.Touch.Strength, 1, 100); g.Name("style", s.Touch.Kind, kStyleNames);
        g.Int("intervalMs", s.Touch.IntervalMs, 15, 250); g.Flag("mouse", s.Touch.Mouse);
    });
    v.Group("keyboard", [&](auto& g) { g.Flag("on", s.Keys.On); g.Int("strength", s.Keys.Strength, 1, 100); g.Name("style", s.Keys.Kind, kStyleNames); });
    v.Group("music", [&](auto& g) {
        g.Flag("on", s.Music.On); g.Int("strength", s.Music.Strength, 1, 100); g.Int("punch", s.Music.Punch, 0, 100);
        g.Int("maxRate", s.Music.MaxRate, 8, 30); g.Name("mode", s.Music.Mode, kMusicNames);
    });
    v.Group("tester", [&](auto& g) { g.Int("strength", s.Tester.Strength, 1, 100); });
}

} // namespace motor
} // namespace epi
