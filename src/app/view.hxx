// SPDX-License-Identifier: MIT
//
// The frame around the six pages: a rail on the left of a wide window, a header with a row of tabs
// above a narrow one.
#pragma once
#include "page_camera.hxx"
#include "page_dashboard.hxx"
#include "page_diagnostics.hxx"
#include "page_glyph.hxx"
#include "page_haptics.hxx"
#include "page_power.hxx"
#include "page_system.hxx"

namespace epi {
namespace app {

class View {
public:
    static constexpr float kRail = 200, kHeader = 46, kTabBar = 58;
    bool SystemJapanese = false;

    int CurrentTab() const { return tab_; }
    void Open(int tab) { tab_ = std::clamp(tab, 0, kTabs - 1); scroll_ = 0; reveal_ = true; }
    static bool Wide(float width, float height) { return width >= 720 || (width >= 600 && width > height * 1.15f); }
    bool Japanese(const Settings& s) const { return s.App.Language == 2 || (s.App.Language == 0 && SystemJapanese); }
    // Something on this page changes by itself, many times a second.
    bool Moving(const Settings& s, const Model& m, double now) const
    {
        switch (tab_) {
        case kGlyph: return GlyphPage::Moving(s.Glyph, m.Glyph);
        case kHaptics: return haptics_.Moving(now) || (s.Haptics.Enabled && s.Haptics.Music.On);
        case kCamera: return m.Flash.RestUntil > now;
        default: return false;
        }
    }
    static const wchar_t* Title(int tab, bool japanese)
    {
        static constexpr const wchar_t* kEnglish[kTabs] = {L"Dashboard", L"Power", L"Glyph", L"Haptics", L"Camera & Flash", L"Diagnostics", L"System"};
        static constexpr const wchar_t* kJapanese[kTabs] = {L"ダッシュボード", L"電源・温度", L"Glyph LED", L"ハプティクス", L"カメラ＆ライト", L"診断", L"システム"};
        return japanese ? kJapanese[tab] : kEnglish[tab];
    }
    // For the row of tabs, where all seven have to fit on a phone.
    static const wchar_t* ShortTitle(int tab, bool japanese)
    {
        static constexpr const wchar_t* kEnglish[kTabs] = {L"Home", L"Power", L"Glyph", L"Haptics", L"Camera", L"Health", L"System"};
        static constexpr const wchar_t* kJapanese[kTabs] = {L"ホーム", L"電源", L"Glyph", L"振動", L"カメラ", L"診断", L"設定"};
        return japanese ? kJapanese[tab] : kEnglish[tab];
    }
    // For the notification area: "54%  +10.98 W  CHARGING"
    std::wstring Summary(const Settings& s, const Model& m)
    {
        ui::Gui unused;
        Settings copy = s;
        Requests out;
        const Ui u{unused, copy, m, out, Japanese(s), 0, 0};
        if (!m.Port.Connected || !u.Has(EPIPORT_VALID_BATTERY)) return u.Battery().Text;
        return std::to_wstring(m.Port.Status.SocPct) + L"%  " + (u.Has(EPIPORT_VALID_RATE) ? Ui::Watts(m.Port.Status.RateMw) + L"  " : L"") + u.Battery().Text;
    }

    Requests Run(Gui& gui, ID2D1RenderTarget* target, const ui::Event& event, double now, int64_t time, float width, float height, Settings* settings, const Model& model)
    {
        Requests out;
        Ui u{gui, *settings, model, out, Japanese(*settings), now, time};
        gui.Begin(target, event, now, width, height);
        if (target) target->Clear(D2D1::ColorF(color::Bg));
        Rect content;
        if (Wide(width, height)) {
            Rail(u, Rect{0, 0, kRail, height});
            content = Rect{kRail, 0, width, height};
        } else {
            Header(u, Rect{0, 0, width, kHeader});
            Tabs(u, Rect{0, kHeader, width, kHeader + kTabBar});
            content = Rect{0, kHeader + kTabBar, width, height};
        }
        Page(u, content, Wide(width, height));
        gui.End();
        return out;
    }

private:
    static constexpr const ui::DotIcon* kIcons[kTabs] = {&ui::icon::Dashboard, &ui::icon::Bolt, &ui::icon::Glyph, &ui::icon::Vibrate, &ui::icon::Camera, &ui::icon::Pulse, &ui::icon::Gear};

    void Page(Ui& u, const Rect& r, bool wide)
    {
        Gui& g = u.G;
        const float inner = std::min(r.right - r.left - 24, 1240.0f), left = r.left + 12;
        g.BeginColumn(left, left + inner, r.top);
        g.BeginScroll(r, &scroll_, tab_);
        if (wide) {
            (void)g.Row(8, 0);
            const Rect title = g.Row(36, 8);
            const float used = g.Dots(title.left + 2, title.top + 8, Gui::Upper(Title(tab_, false)), 2.6f);
            if (u.Japanese) g.Text(Rect{title.left + used + 18, title.top, title.right, title.bottom - 2}, Title(tab_, true), 13, color::Secondary);
        } else (void)g.Row(6, 0);
        g.SplitColumns(tab_ != kDashboard && inner >= 640 ? 2 : 1);
        switch (tab_) {
        case kPower: power_.Run(u); break;
        case kGlyph: glyph_.Run(u); break;
        case kHaptics: haptics_.Run(u); break;
        case kCamera: camera_.Run(u); break;
        case kDiagnostics: diagnostics_.Run(u); break;
        case kSystem: system_.Run(u); break;
        default: dashboard_.Run(u); break;
        }
        g.EndScroll();
        if (u.Out.Tab) Open(*u.Out.Tab);
    }

    void Rail(Ui& u, const Rect& r)
    {
        Gui& g = u.G;
        g.Fill(Rect{r.right - 1, r.top, r.right, r.bottom}, color::Border);
        g.Dots(r.left + 18, r.top + 16, L"SPACEWAR", 2.2f);
        g.Dots(r.left + 18, r.top + 37, L"MANAGER", 1.5f, color::Secondary);
        g.Circle({r.left + 18 + Gui::DotsWidth(L"MANAGER", 1.5f) + 10, r.top + 42}, 3, color::Signal);
        float y = r.top + 64;
        const float step = std::clamp((r.bottom - y - 8) / kTabs, 40.0f, 48.0f);
        for (int i = 0; i < kTabs; ++i, y += step) {
            const Rect cell{r.left + 10, y, r.right - 12, y + step - 4};
            const Gui::Press p = g.Area(Gui::Id("tab", i), cell);
            const bool on = tab_ == i;
            if (on) g.Fill(cell, color::Display, 10);
            else if (p.Hover || p.Held) g.Fill(cell, color::Raised, 10);
            const float middle = (cell.top + cell.bottom) / 2;
            g.Icon(cell.left + 12, middle - 8.1f, *kIcons[i], 1.8f, on ? color::Bg : color::Primary);
            g.Fit(Rect{cell.left + 40, cell.top, cell.right - 6, cell.bottom}, Title(i, u.Japanese), 13, on ? color::Bg : color::Primary, Align::Left, on);
            if (p.Clicked) Open(i);
        }
        if (r.bottom - y < 96) return;          // the battery, always in sight
        const EPIPORT_STATUS& s = u.PortStatus();
        const Rect box{r.left + 18, r.bottom - 80, r.right - 18, r.bottom - 16};
        g.Fill(Rect{box.left, box.top - 12, box.right, box.top - 11}, color::Border);
        const bool known = u.Has(EPIPORT_VALID_BATTERY);
        g.Dots(box.left, box.top + 2, known ? std::to_wstring(s.SocPct) + L"%" : L"--%", 2.6f);
        g.Mono(Rect{box.left + 70, box.top, box.right, box.top + 22}, u.Has(EPIPORT_VALID_RATE) ? Ui::Watts(s.RateMw) : L"", 12, color::Primary, Align::Right);
        const Ui::Status state = u.Battery();
        g.Fit(Rect{box.left, box.top + 28, box.right, box.top + 46}, state.Text, 11, state.Color);
        g.Mono(Rect{box.left, box.top + 46, box.right, box.bottom}, kVersion, 10, color::Muted);
    }

    static void Header(Ui& u, const Rect& r)
    {
        Gui& g = u.G;
        const float used = g.Dots(r.left + 16, r.top + 17, L"SPACEWAR", 1.9f);
        g.Dots(r.left + 16 + used + 10, r.top + 17, L"MANAGER", 1.9f, color::Secondary);
        const bool known = u.Has(EPIPORT_VALID_BATTERY);
        const Ui::Status state = u.Battery();
        const std::wstring level = known ? std::to_wstring(u.PortStatus().SocPct) + L"%" : L"--%";
        const float left = r.right - 16 - Gui::DotsWidth(level, 1.9f);
        g.Dots(left, r.top + 17, level, 1.9f);
        g.Circle({left - 10, r.top + 23.5f}, 3.5f, state.Color);
        if (u.M.TorchOn) g.Icon(left - 38, r.top + 15, ui::icon::Torch, 1.8f, color::Display);
    }

    void Tabs(Ui& u, const Rect& r)
    {
        Gui& g = u.G;
        float widths[kTabs], total = 0;
        for (int i = 0; i < kTabs; ++i) total += widths[i] = std::max(38.0f, g.TextWidth(ShortTitle(i, u.Japanese), 10.5f, true) + 8);
        const float room = r.right - r.left - 16;
        if (total < room) { for (float& w : widths) w += (room - total) / kTabs; total = room; }
        const float most = total - room;
        if (g.PressedIn(r)) tabScroll_ -= g.DragX();
        tabScroll_ -= g.WheelIn(r) * 60;
        if (reveal_) {
            float at = 0;
            for (int i = 0; i < tab_; ++i) at += widths[i];
            tabScroll_ = at + widths[tab_] / 2 - room / 2;
            reveal_ = false;
        }
        tabScroll_ = std::clamp(tabScroll_, 0.0f, std::max(0.0f, most));
        g.PushClip(Rect{r.left, r.top, r.right, r.bottom - 1});
        float x = r.left + 8 - tabScroll_;
        for (int i = 0; i < kTabs; ++i) {
            const Rect cell{x + 1, r.top + 2, x + widths[i] - 1, r.bottom - 8};
            x += widths[i];
            const Gui::Press p = g.Area(Gui::Id("tab", i), cell);
            const bool on = tab_ == i;
            if (on) g.Fill(cell, color::Display, 10);
            else if (p.Hover || p.Held) g.Fill(cell, color::Raised, 10);
            g.Icon((cell.left + cell.right) / 2 - 8.1f, cell.top + 7, *kIcons[i], 1.8f, on ? color::Bg : color::Primary);
            g.Text(Rect{cell.left + 1, cell.top + 28, cell.right - 1, cell.bottom - 3}, ShortTitle(i, u.Japanese), 10.5f, on ? color::Bg : color::Secondary, Align::Center, on);
            if (p.Clicked) Open(i);
        }
        g.PopClip();
        g.Fill(Rect{r.left, r.bottom - 1, r.right, r.bottom}, color::Border);
    }

    int tab_ = kDashboard;
    float scroll_ = 0, tabScroll_ = 0;
    bool reveal_ = true;
    DashboardPage dashboard_;
    PowerPage power_;
    GlyphPage glyph_;
    HapticsPage haptics_;
    CameraPage camera_;
    DiagnosticsPage diagnostics_;
    SystemPage system_;
};

} // namespace app
} // namespace epi
