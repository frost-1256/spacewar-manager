// SPDX-License-Identifier: MIT
//
// What every page gets: the widgets, the settings, what the drivers say, and a place for requests.
// A page changes *Settings; everything else leaves through Requests. No page talks to a driver.
#pragma once
#include "../common/audio_capture.hxx"
#include "../common/autostart.hxx"
#include "../common/gui.hxx"
#include "../glyph/controller.hxx"
#include "../glyph/phone.hxx"
#include "../haptics/music_hits.hxx"
#include "../haptics/player.hxx"
#include "../port/controller.hxx"
#include "../port/history.hxx"
#include "../port/notices.hxx"
#include "../system/cellular.hxx"
#include "../system/devices.hxx"
#include "../system/display.hxx"
#include "../system/platform.hxx"
#include "../system/shell.hxx"
#include "../system/ufs.hxx"
#include "settings.hxx"
#include "touch_wake.hxx"
#include <ctime>
#include <optional>

namespace epi {
namespace app {

using ui::Align;
using ui::Font;
using ui::Gui;
using ui::Point;
using ui::Rect;
using ui::SliderStyle;
namespace color = ui::color;
constexpr uint32_t kAmber = 0xE8A33D, kBlue = 0x6FA8FF;

struct Model {
    port::Snapshot Port;
    port::History History;
    led::Snapshot Glyph;
    motor::Snapshot Haptics;
    motor::AudioFeatures Drums;
    flash::Snapshot Flash;
    TouchSnapshot Touch;
    bool TorchOn = false;                       // what the switch shows: the wish, until the driver has answered
    bool HapticsRefused = false;                // the driver is there, but only for administrators
    bool InputFailed = false;                   // Raw Input refused
    std::wstring AudioText, Message;            // the sound input; the last file operation
    bool Scanned = false;                       // the next ones are known
    sys::DeviceScan Devices;
    sys::DisplayInfo Display;
    sys::Rotation Rotation = sys::Rotation::Unknown;
    bool Elevated = false;
    LONG RateError = DISP_CHANGE_SUCCESSFUL;    // of the last change
    int WantedHz = 0;                           // on its way
    bool RotationFailed = false, DwmFailed = false;
    bool AutoStart = false, AutoStartFailed = false;
    sys::PlatformInfo Platform;                 // read when the diagnostics page is opened
    bool Diagnosing = false;
    sys::GuardOutcome Guard;
    sys::CellularInfo Cellular;
    bool CellularSwitching = false;
    sys::SimSwitchOutcome SimSwitch;
    sys::UfsInfo Ufs;
    bool UfsQuerying = false;
    sys::UfsQueryOutcome UfsQuery;
    int Copied = 0;                             // the report: 1 it is in the clipboard, -1 it did not work
    uint32_t Legacy = 0, Studios = 0;           // bit n: autostart entry, running window of ui::kLegacyValues[n]
};

enum class FileDialog { None, SavePreset, LoadPreset, SaveSequence, LoadSequence };
struct Requests {
    bool Changed = false;                       // *Settings
    bool Port = false;                          // Settings::Port: something for the driver
    std::optional<flash::Wish> Flash;
    std::optional<motor::Hit> Play;
    bool Transport = false, Playing = false;    // of the sequencer
    uint32_t Step = 0;
    FileDialog Dialog = FileDialog::None;
    int Hz = 0;
    std::optional<bool> AutoStart, Rotation;
    bool DropLegacy = false, OpenCamera = false, OpenDisplay = false, OpenSignIn = false, OpenCellular = false, RestartDwm = false, Rescan = false;
    bool Diagnose = false, ClearGuard = false;
    std::optional<int> SwitchSim;
    bool RefreshUfs = false, QueryUfsElevated = false;
    std::wstring Copy;                          // for the clipboard
    std::optional<int> Tab;                     // another page
    bool Hide = false, Exit = false;
};

// Green, gray or red: the driver as Windows sees it, and if this program can use it.
inline sys::Health HealthOf(const Model& m, int device)
{
    const sys::Health base = m.Devices.Devices[device].State;
    bool open = false, trouble = false;
    switch (device) {
    case sys::kDevPort: open = m.Port.Connected; break;
    case sys::kDevGlyph: open = m.Glyph.Connected; trouble = !m.Glyph.Status.Ready || m.Glyph.LastResult == led::DevResult::Hardware; break;
    case sys::kDevHaptics: open = m.Haptics.Connected; trouble = (m.Haptics.Status.Blocked & ~EPIHAP_BLOCK_NOT_PROBED) != 0; break;
    case sys::kDevFlash: open = m.Flash.Connected; trouble = (boost::LightTrouble(m.Flash.Status) & ~EPIFLASH_BLOCK_NOT_PROBED) != 0; break;
    default: return base;
    }
    if (open) return trouble ? sys::Health::Fault : sys::Health::Online;
    return base == sys::Health::Online ? sys::Health::Fault : base;             // it runs, but cannot be used
}
inline int16_t SocPeak(const Model& m) { return m.Port.Connected && m.Port.Thermal.Valid != 0 ? static_cast<int16_t>(std::clamp(m.Port.Thermal.HottestDeciC, -1000l, 2000l)) : port::kNoTemperature; }

// What the page knows about the boost converter. The workers ask the drivers again before they switch something on.
inline boost::Block ShareBlock(const Model& m)
{
    if (m.Port.Connected && boost::UsbPower(m.Port.Status)) return boost::Block::Usb;
    if (m.Port.Connected && m.Port.Status.ReverseBlocker == EPIPORT_REVERSE_FLASH) return boost::Block::Light;
    return m.TorchOn || (m.Flash.Connected && boost::LightOn(m.Flash.Status)) ? boost::Block::Light : boost::Block::None;
}
inline boost::Block LightBlock(const Settings& s, const Model& m) { return s.Port.Reverse || (m.Port.Connected && boost::ShareOn(m.Port.Status)) ? boost::Block::Share : boost::Block::None; }

class Ui {
public:
    Gui& G;
    Settings& S;
    const Model& M;
    Requests& Out;
    bool Japanese;
    double Now;
    int64_t Time;                               // seconds since 1970

    const wchar_t* L(const wchar_t* english, const wchar_t* japanese) const { return Japanese ? japanese : english; }
    const wchar_t* Missing() const { return L(L"Not connected", L"未接続"); }

    void Changed(bool changed = true) { if (changed) Out.Changed = true; }
    void SendPort() { Out.Port = Out.Changed = true; }
    // The wish as far as the driver can follow it now.
    const EPIPORT_STATUS& PortStatus() const { return M.Port.Status; }
    bool Has(ULONG valid) const { return M.Port.Connected && (M.Port.Status.Valid & valid) != 0; }
    bool Flag(ULONG flag) const { return M.Port.Connected && (M.Port.Status.Flags & flag) != 0; }

    // --- Rows ---
    void Line(const wchar_t* name, const std::wstring& value, uint32_t rgb = color::Primary)
    {
        const Rect r = G.Row(30, 0);
        const float room = r.right - r.left, left = std::min(G.TextWidth(name, 13) + 1, room * 0.6f);
        G.Fit(Rect{r.left, r.top, r.left + left, r.bottom}, name, 13, color::Secondary);
        G.Fit(Rect{r.left + left + 8, r.top, r.right, r.bottom}, value, 13, rgb, Align::Right, false, Gui::Plain(value) ? Font::Mono : Font::Sans);
        G.Fill(Rect{r.left, r.bottom - 1, r.right, r.bottom}, color::Line);
    }
    bool Check(const char* id, const wchar_t* label, bool* value, bool enabled = true)
    {
        const bool clicked = G.Toggle(Gui::Id(id), G.Row(44, 4), label, value, enabled);
        Changed(clicked);
        return clicked;
    }
    template <class T> bool Slide(const char* id, int index, const std::wstring& label, T* value, int lo, int hi, const SliderStyle& style = {}, const std::wstring& note = {})
    {
        int v = static_cast<int>(*value);
        if (!G.Slider(Gui::Id(id, index), label, &v, lo, hi, style, note)) return false;
        *value = static_cast<T>(v);
        Out.Changed = true;
        return true;
    }
    static SliderStyle Unit(const wchar_t* unit, int step = 1, bool log = false) { SliderStyle s; s.Unit = unit; s.Step = step; s.Log = log; return s; }
    // Asks once before it restarts the desktop window manager. sure: the state of this place.
    void RestartDwm(const char* id, bool* sure, const wchar_t* label)
    {
        if (!*sure) {
            if (G.Button(Gui::Id(id), G.Row(44, 8), label)) *sure = true;
        } else {
            (void)G.Banner(L(L"The screen goes black for a moment, and some programs may close. Save your work first.", L"画面が一瞬暗くなり、終了するアプリもあります。先に作業を保存してください。"));
            const Rect r = G.Row(48, 8);
            if (G.Button(Gui::Id(id, 1), Gui::Cell(r, 0, 2), L(L"Cancel", L"キャンセル"))) *sure = false;
            const Rect yes = Gui::Cell(r, 1, 2);
            if (G.Button(Gui::Id(id, 2), yes, L(L"     Restart", L"     再起動する"), true)) { *sure = false; Out.RestartDwm = true; }
            G.Icon(yes.left + 14, (yes.top + yes.bottom) / 2 - 8.1f, ui::icon::Shield, 1.8f, color::Bg);
        }
        if (M.DwmFailed) G.Note(L(L"Not done: Windows did not start it.", L"実行されませんでした。"), color::SignalText);
    }
    // Buttons side by side. on: the index that is chosen, -1 for none. Returns the one that was pressed, or -1.
    int Pick(const char* id, const wchar_t* const* names, int count, int on, int perRow, float height = 40, bool enabled = true)
    {
        int pressed = -1;
        Rect row = {};
        for (int i = 0; i < count; ++i) {
            if (i % perRow == 0) row = G.Row(height, i + perRow < count ? 6.0f : 10.0f);
            if (G.Button(Gui::Id(id, i), Gui::Cell(row, i % perRow, perRow, 6), names[i], on == i, enabled)) pressed = i;
        }
        return pressed;
    }
    template <class E, size_t N> bool Choice(const char* id, const wchar_t* const (&names)[N], E* value, int perRow = static_cast<int>(N), float height = 40)
    {
        const int pressed = Pick(id, names, static_cast<int>(N), static_cast<int>(*value), perRow, height);
        if (pressed < 0) return false;
        *value = static_cast<E>(pressed);
        Out.Changed = true;
        return true;
    }
    // A round frame with a short text. right: where it ends. Returns where it begins.
    float Badge(float right, float top, const std::wstring& text, uint32_t rgb, bool filled = false)
    {
        const float width = G.TextWidth(text, 11, false, Gui::Plain(text) ? Font::Mono : Font::Sans) + 22;
        const Rect r{right - width, top, right, top + 22};
        if (filled) G.Fill(r, rgb, 11);
        else G.Frame(r, rgb, 11);
        G.Mono(r, text, 11, filled ? color::Bg : rgb, Align::Center);
        return r.left;
    }
    // In a card whose driver is not there.
    void NotConnected(const wchar_t* why)
    {
        const Rect r = G.Row(26, 6);
        G.Circle({r.left + 5, (r.top + r.bottom) / 2}, 4, color::Muted);
        G.Text(Rect{r.left + 18, r.top, r.right, r.bottom}, Missing(), 13, color::Primary, Align::Left, true);
        G.Note(why);
    }
    static uint32_t HealthColor(sys::Health h) { return h == sys::Health::Online ? color::Success : h == sys::Health::Absent || h == sys::Health::Disabled ? color::Muted : color::SignalText; }
    std::wstring HealthText(sys::Health h) const
    {
        switch (h) {
        case sys::Health::Online: return L"OK";
        case sys::Health::Disabled: return L(L"Disabled", L"無効");
        case sys::Health::Fault: return L(L"Error", L"エラー");
        default: return L(L"Missing", L"未検出");
        }
    }

    // --- Texts ---
    static std::wstring Print(const wchar_t* format, ...)
    {
        wchar_t text[200];
        va_list arguments;
        va_start(arguments, format);
        (void)_vsnwprintf_s(text, std::size(text), _TRUNCATE, format, arguments);
        va_end(arguments);
        return text;
    }
    static std::wstring Watts(long mw) { return Print(L"%+.2f W", static_cast<double>(mw) / 1000); }
    static std::wstring Degrees(int16_t deciC) { return deciC == port::kNoTemperature ? L"\u2013" : Print(L"%.1f\u00B0C", deciC / 10.0); }
    // "9.02 V / 1.48 A \u2014 13.3 W"
    static std::wstring PowerText(ULONG mv, ULONG ma) { return Print(L"%.2f V / %.2f A \u2014 %.1f W", mv / 1000.0, ma / 1000.0, mv / 1000.0 * ma / 1000.0); }

    static uint32_t StateColor(port::PowerState s)
    {
        return s == port::PowerState::Charging || s == port::PowerState::Full ? color::Success : port::Paused(s) ? kAmber : s == port::PowerState::NoData ? color::Muted : color::Primary;
    }
    struct Status { std::wstring Text; uint32_t Color; };
    // The badge of the battery: what matters most first.
    Status Battery() const
    {
        const EPIPORT_STATUS& s = M.Port.Status;
        if (!M.Port.Connected) return {M.Port.OldDriver ? L(L"OLD DRIVER", L"ドライバーが古い") : L(L"NOT CONNECTED", L"未接続"), color::Secondary};
        if (Flag(EPIPORT_FLAG_REVERSE)) return {L(L"BATTERY SHARE 5 W", L"バッテリーシェア 5 W"), color::SignalText};
        const port::PowerState state = port::StateOf(s);
        const bool qi = Has(EPIPORT_VALID_WIRELESS) && s.WirelessOnline != 0;
        const bool pd = Has(EPIPORT_VALID_USB) && (s.ChargerType == EPIPORT_CHARGER_PD || s.ChargerType == EPIPORT_CHARGER_PPS);
        switch (state) {
        case port::PowerState::Bypass: return {L(L"BYPASS", L"給電パススルー"), kAmber};
        case port::PowerState::LimitPaused: return {L(L"LIMIT REACHED", L"上限で停止中"), kAmber};
        case port::PowerState::Full: return {L(L"FULL", L"満充電"), color::Success};
        case port::PowerState::Charging: return {qi ? L(L"QI WIRELESS", L"Qi ワイヤレス充電") : pd ? L(L"USB-PD", L"USB-PD 充電中") : L(L"CHARGING", L"充電中"), color::Success};
        case port::PowerState::PluggedIn: return {L(L"PLUGGED IN", L"電源接続中"), color::Primary};
        case port::PowerState::OnBattery: return {L(L"DISCHARGING", L"バッテリー駆動"), color::Primary};
        default: return {L(L"NO DATA", L"データなし"), color::Secondary};
        }
    }
    std::wstring Duration(int minutes) const { return minutes >= 60 ? Print(L(L"%d h %02d min", L"%d時間%02d分"), minutes / 60, minutes % 60) : Print(L(L"%d min", L"%d分"), minutes); }
    std::wstring Eta() const
    {
        if (!M.Port.Connected) return M.Port.OldDriver ? L(L"EpiPort 1.0.0.7 is needed", L"EpiPort 1.0.0.7 が必要です") : L(L"EpiPort driver not found", L"EpiPort ドライバーが見つかりません");
        const std::wstring about = std::wstring(L(L"about ", L"約")) + Duration(M.Port.Eta.Minutes);
        switch (M.Port.Eta.To) {
        case port::Goal::Full: return L(L"Full in ", L"満充電まで ") + about;
        case port::Goal::Limit: return L(L"At the limit in ", L"上限まで ") + about;
        case port::Goal::Empty: return L(L"Remaining: ", L"残り ") + about;
        default: break;
        }
        switch (port::StateOf(M.Port.Status)) {
        case port::PowerState::Bypass: return L(L"Runs from the charger, the battery rests", L"充電器から直接給電中（電池は休止）");
        case port::PowerState::LimitPaused: return L(L"Limit reached, runs from the charger", L"上限に到達。充電器から給電中");
        case port::PowerState::Full: return L(L"The battery is full", L"満充電です");
        case port::PowerState::PluggedIn: return L(L"Connected, not charging", L"接続中（充電していません）");
        case port::PowerState::NoData: return L(L"No battery data", L"電池の情報がありません");
        default: return L(L"Estimating\u2026", L"計算中\u2026");
        }
    }
    const wchar_t* GlyphMode() const
    {
        if (!S.Glyph.On) return L(L"Off", L"オフ");
        switch (S.Glyph.ActiveMode) {
        case led::Mode::Passthrough: return L(L"Dynamic Lighting", L"動的ライティング");
        case led::Mode::Manual: return L(L"Solid", L"点灯");
        case led::Mode::Raw: return L(L"Raw 16ch", L"RAW 16ch");
        case led::Mode::Effect: return L(L"Pattern", L"パターン");
        case led::Mode::Battery: return L(L"Battery gauge", L"バッテリーゲージ");
        case led::Mode::Music: return L(L"Music sync", L"音楽シンク");
        default: return L(L"Sequencer", L"シーケンサー");
        }
    }
    // 60 / 90 / 120, and what the display cannot do stays gray.
    void RatePills(const char* id, const Rect& r)
    {
        const wchar_t* const names[] = {L"60", L"90", L"120"};
        for (int i = 0; i < 3; ++i) {
            const int hz = sys::kRates[i];
            const bool possible = sys::RateFor(M.Display.Rates, hz) != 0, on = sys::SameRate(M.WantedHz != 0 ? M.WantedHz : M.Display.Hz, hz);
            if (G.Button(Gui::Id(id, i), Gui::Cell(r, i, 3, 5), names[i], on, possible) && !on) Out.Hz = hz;
        }
    }
    std::wstring RateText() const { return M.Display.Hz ? Print(L"%d Hz", M.Display.Hz) : std::wstring(L"\u2013"); }
    void RateNote()
    {
        if (M.RateError != DISP_CHANGE_SUCCESSFUL) G.Note(Print(L(L"The display driver did not accept this rate (%ld).", L"ディスプレイドライバーがこのレートを受け付けませんでした（%ld）。"), M.RateError), color::SignalText);
    }
    // Battery share cannot be switched on without EpiPmicGlink, nor with a charger. Off always works.
    bool ShareUsable() const { return M.Port.Connected && M.Port.Status.Blocked[EPIPORT_CAP_REVERSE] == 0; }
    bool ShareAllowed() const
    {
        const ULONG blocker = M.Port.Status.ReverseBlocker;
        return ShareUsable() && ShareBlock(M) == boost::Block::None && blocker != EPIPORT_REVERSE_USB && blocker != EPIPORT_REVERSE_WIRELESS;
    }
};

} // namespace app
} // namespace epi
