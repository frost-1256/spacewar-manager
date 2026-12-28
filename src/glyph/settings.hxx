// SPDX-License-Identifier: MIT
//
// Everything the user can set, and its JSON form. One function lists all fields for reading
// and writing, so the two cannot differ. Reading clamps every number and skips what is missing.
#pragma once
#include "aw21018.hxx"
#include "../common/fields.hxx"
#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace epi {
namespace led {

using glyph::kChannels;

enum class Mode { Passthrough, Manual, Raw, Effect, Battery, Music, Sequence, Count };
enum class Effect { Breathing, Spinner, Wave, Bounce, Strobe, Pulse, Twinkle, Count };
enum class MusicStyle { HyperSplit, VuBeat, WholeStrobe, WavePulse, Count };
inline constexpr const char* kModeNames[] = {"dynamicLighting", "manual", "raw", "effect", "battery", "music", "sequence"};
inline constexpr const char* kEffectNames[] = {"breathing", "spinner", "wave", "bounce", "strobe", "pulse", "twinkle"};
inline constexpr const char* kMusicNames[] = {"hyperSplit", "vuBeat", "wholeStrobe", "wavePulse"};
static_assert(std::size(kModeNames) == static_cast<size_t>(Mode::Count) && std::size(kEffectNames) == static_cast<size_t>(Effect::Count) &&
              std::size(kMusicNames) == static_cast<size_t>(MusicStyle::Count), "names");

using Levels = std::array<uint16_t, kChannels>;
constexpr uint32_t kMaxSteps = 256;

struct Settings {
    bool On = true;                             // false: dark, whatever the mode is
    Mode ActiveMode = Mode::Passthrough;
    int Current = glyph::kGlobalCurrentMax;     // GCCR
    int Master = 100;                           // percent, not for exact PWM
    bool Gamma = true;                          // not for exact PWM
    Levels Manual = {};

    struct { Levels Level = {}; std::array<uint8_t, kChannels> Scaling = {}; bool ShowUnused = false; } Raw;    // exact PWM
    struct { Effect Kind = Effect::Breathing; float Speed = 0.4f; int Min = 0, Max = 100; int Spread = 0; bool Reverse = false;
             uint32_t Mask = glyph::kMaskWhite; } Fx;
    struct { int Level = 80; bool PulseDot = true, PulseRing = false, LowRed = true; } Battery;
    struct { MusicStyle Style = MusicStyle::HyperSplit; bool SpectrumBar = false, PeakHold = true, AutoGain = true, RedBeat = true;
             int Punch = 75;
             int GainDb = 0, AttackMs = 1, DecayMs = 120, GateDb = -65, Floor = 0, Max = 100;
             uint32_t Mask = glyph::kMaskWhite; bool BatteryWhenSilent = true; } Music;
    struct { int StepMs = 120; bool Loop = true, Smooth = false, Exact = true; std::vector<Levels> Steps = std::vector<Levels>(16); } Seq;
    bool ReleaseOnExit = true;                  // give the lights back to Windows

    Settings() { ResetScaling(); }
    void ResetScaling() { for (uint32_t i = 0; i < kChannels; ++i) Raw.Scaling[i] = glyph::kScaling[i]; }
};

enum class Part { All, Preset, Sequence };      // a preset leaves the App section alone

template <class V, class S>
void Fields(V& v, S& s, Part part)
{
    constexpr int kFull = glyph::kMaxLevel;
    if (part != Part::Sequence) {
        v.Name("mode", s.ActiveMode, kModeNames);
        v.Int("globalCurrent", s.Current, 1, glyph::kGlobalCurrentMax);
        v.Int("master", s.Master, 0, 100);
        v.Flag("gamma", s.Gamma);
        v.List("manual", s.Manual, kFull);
        v.Group("raw", [&](auto& g) { g.List("levels", s.Raw.Level, kFull); g.List("scaling", s.Raw.Scaling, 255); g.Flag("showUnused", s.Raw.ShowUnused); });
        v.Group("effect", [&](auto& g) {
            g.Name("kind", s.Fx.Kind, kEffectNames);
            g.Float("speed", s.Fx.Speed, 0.05f, 8.0f);
            g.Int("min", s.Fx.Min, 0, 100); g.Int("max", s.Fx.Max, 0, 100); g.Int("spread", s.Fx.Spread, 0, 100);
            g.Flag("reverse", s.Fx.Reverse);
            g.Int("channelMask", s.Fx.Mask, 0, glyph::kMaskChannels);
        });
        v.Group("battery", [&](auto& g) {
            g.Int("level", s.Battery.Level, 1, 100);
            g.Flag("pulseDot", s.Battery.PulseDot); g.Flag("pulseRing", s.Battery.PulseRing); g.Flag("lowRed", s.Battery.LowRed);
        });
        // Files of the first version had "music" with other modes and values that look dull with
        // this analysis. They are not read, so that everyone starts with the new defaults.
        v.Group("musicSync", [&](auto& g) {
            g.Name("style", s.Music.Style, kMusicNames);
            g.Flag("spectrumBar", s.Music.SpectrumBar); g.Flag("peakHold", s.Music.PeakHold); g.Flag("autoGain", s.Music.AutoGain); g.Flag("redBeat", s.Music.RedBeat);
            g.Flag("batteryWhenSilent", s.Music.BatteryWhenSilent);
            g.Int("punch", s.Music.Punch, 0, 100);
            g.Int("gainDb", s.Music.GainDb, -24, 36); g.Int("attackMs", s.Music.AttackMs, 1, 300); g.Int("decayMs", s.Music.DecayMs, 20, 1000);
            g.Int("gateDb", s.Music.GateDb, -90, -10); g.Int("floor", s.Music.Floor, 0, 100); g.Int("max", s.Music.Max, 0, 100);
            g.Int("channelMask", s.Music.Mask, 0, glyph::kMaskChannels);
        });
    }
    v.Group("sequence", [&](auto& g) {
        g.Int("stepMs", s.Seq.StepMs, 16, 5000);
        g.Flag("loop", s.Seq.Loop); g.Flag("smooth", s.Seq.Smooth); g.Flag("exactPwm", s.Seq.Exact);
        g.Lists("steps", s.Seq.Steps, kMaxSteps, kFull);
    });
    if (part == Part::All) { v.Flag("on", s.On); v.Flag("releaseOnExit", s.ReleaseOnExit); }
}

inline std::string SaveJson(const Settings& s, Part part)
{
    ui::JsonWriter w;
    w.Out.Set("format", ui::Json::Str("EpiGlyphStudio"));
    w.Out.Set("version", ui::Json::Num(1));
    Fields(w, s, part);
    return w.Out.Write();
}

// Presets and sequences have the format of EpiGlyph Studio, so its files can be used here, and the other way round.
// Changes only what the file contains. *s stays as it is if the text is no file of this program.
inline bool LoadJson(const std::string& text, Settings* s, Part part)
{
    ui::Json root;
    if (!ui::Json::Parse(text, &root)) return false;
    const ui::Json* format = root.Find("format");
    if (!format || format->String != "EpiGlyphStudio") return false;
    ui::JsonReader r(&root);
    Fields(r, *s, part);
    return true;
}

} // namespace led
} // namespace epi
