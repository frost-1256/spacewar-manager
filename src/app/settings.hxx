// SPDX-License-Identifier: MIT
//
// Everything that Spacewar Manager remembers: settings.json in %LOCALAPPDATA%\SpacewarManager.
#pragma once
#include "../flash/flash.hxx"
#include "../glyph/settings.hxx"
#include "../haptics/settings.hxx"
#include "../port/settings.hxx"

namespace epi {
namespace app {

inline constexpr wchar_t kVersion[] = L"1.0.0.11";
enum Tab { kDashboard, kPower, kGlyph, kHaptics, kCamera, kDiagnostics, kSystem, kTabs };

struct Settings {
    port::Wish Port;                            // Bypass and Reverse are never saved
    led::Settings Glyph;
    motor::Settings Haptics;
    struct { int Ma = 100; } Flash;             // the light itself is never saved
    struct { bool DoubleTapToWake = false, ProximityPocketGuard = true; } Touch;
    struct { bool Apply = true, Tray = true, Notify = true; int Language = 0; } App;    // Language: 0 system, 1 English, 2 Japanese
    struct { int Hours = 24, Minutes = 5, Metric = 0; } Graph;
};

template <class V, class S>
void Fields(V& v, S& s)
{
    v.Group("app", [&](auto& g) { g.Int("language", s.App.Language, 0, 2); g.Flag("tray", s.App.Tray); g.Flag("notifications", s.App.Notify); g.Flag("applyAtStart", s.App.Apply); });
    v.Group("power", [&](auto& g) { port::Fields(g, s.Port); });
    v.Group("glyph", [&](auto& g) { led::Fields(g, s.Glyph, led::Part::All); });
    v.Group("haptics", [&](auto& g) { motor::Fields(g, s.Haptics); });
    v.Group("flash", [&](auto& g) { g.Int("torchMa", s.Flash.Ma, flash::kTorchMin, flash::kTorchMax); });
    v.Group("touch", [&](auto& g) { g.Flag("doubleTapToWake", s.Touch.DoubleTapToWake); g.Flag("proximityPocketGuard", s.Touch.ProximityPocketGuard); });
    v.Group("graph", [&](auto& g) { g.Int("hours", s.Graph.Hours, 1, 24); g.Int("minutes", s.Graph.Minutes, 5, 30); g.Int("metric", s.Graph.Metric, 0, 3); });
}

inline std::string SaveJson(const Settings& s)
{
    ui::JsonWriter w;
    w.Out.Set("format", ui::Json::Str("SpacewarManager"));
    w.Out.Set("version", ui::Json::Num(1));
    Fields(w, s);
    return w.Out.Write();
}
// Changes only what the file contains. *s stays as it is if the text is no file of this program.
inline bool LoadJson(const std::string& text, Settings* s)
{
    ui::Json root;
    if (!ui::Json::Parse(text, &root)) return false;
    const ui::Json* format = root.Find("format");
    if (!format || format->String != "SpacewarManager") return false;
    ui::JsonReader r(&root);
    Fields(r, *s);
    s->Flash.Ma = flash::RoundMa(s->Flash.Ma);
    s->Graph.Hours = s->Graph.Hours <= 1 ? 1 : s->Graph.Hours <= 6 ? 6 : 24;
    s->Graph.Minutes = s->Graph.Minutes <= 5 ? 5 : 30;
    return true;
}

} // namespace app
} // namespace epi
