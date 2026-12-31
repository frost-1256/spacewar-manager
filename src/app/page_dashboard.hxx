// SPDX-License-Identifier: MIT
//
// The first page: the battery, six quick switches, and the state of the drivers.
#pragma once
#include "ui.hxx"

namespace epi {
namespace app {

class DashboardPage {
public:
    void Run(Ui& u)
    {
        Gui& g = u.G;
        g.Section(u.L(L"Battery", L"バッテリー"));
        Hero(u);
        g.JoinColumns();
        Quick(u);
        g.Section(u.L(L"Cellular", L"モバイル通信"));
        Cellular(u);
        g.Section(u.L(L"Drivers", L"ドライバー"));
        Drivers(u);
    }

private:
    static void Hero(Ui& u)
    {
        Gui& g = u.G;
        const EPIPORT_STATUS& s = u.PortStatus();
        const bool known = u.Has(EPIPORT_VALID_BATTERY), roomy = g.Width() >= 560;
        const float pitch = roomy ? 9.0f : 7.0f, height = 7 * pitch;
        const Rect top = g.Row(height, 14);
        g.Dots(top.left, top.top, known ? std::to_wstring(s.SocPct) + L"%" : L"--%", pitch, known && s.SocPct < 15 ? color::SignalText : color::Display);
        const Ui::Status state = u.Battery();
        const float middle = top.left + 23 * pitch + 14;
        if (!roomy) {
            u.Badge(top.right, top.top - 2, state.Text, state.Color);
            g.Mono(Rect{middle, top.top + 24, top.right, top.bottom + 2}, u.Has(EPIPORT_VALID_RATE) ? Ui::Watts(s.RateMw) : L"\u2013", 20, color::Display, Align::Right);
        } else {
            u.Badge(top.right, top.top, state.Text, state.Color);
            g.Mono(Rect{middle, top.top + 24, top.right, top.bottom}, u.Has(EPIPORT_VALID_RATE) ? Ui::Watts(s.RateMw) : L"\u2013", 28, color::Display, Align::Right);
        }
        const Rect bar = g.Row(12, 10);
        for (int i = 0; i < 20; ++i) g.Fill(Gui::Cell(bar, i, 20, 3), known && static_cast<int>(s.SocPct) > i * 5 ? (s.SocPct < 15 ? color::SignalText : color::Display) : color::Line, 2);
        if (known && u.S.Port.LimitOn) {
            const float x = bar.left + (bar.right - bar.left) * static_cast<float>(u.S.Port.Limit) / 100;
            g.Fill(Rect{x - 1, bar.top - 4, x + 1, bar.bottom + 4}, color::Signal);
        }
        g.Fit(g.Row(20, 8), u.Eta(), 13, u.M.Port.Connected ? color::Primary : color::Secondary);

        const std::wstring none = L"\u2013";
        const struct { const wchar_t* Name; std::wstring Value; } cells[4] = {
            {u.L(L"VOLTAGE", L"電圧"), known ? Ui::Print(L"%.2f V", s.VoltageMv / 1000.0) : none},
            {u.L(L"CURRENT", L"電流"), u.Has(EPIPORT_VALID_RATE) ? Ui::Print(L"%+ld mA", s.CurrentMa) : none},
            {u.L(L"BATTERY", L"電池温度"), u.Has(EPIPORT_VALID_TEMP) ? Ui::Degrees(static_cast<int16_t>(s.TempDeciC)) : none},
            {u.L(L"SOC PEAK", L"SoC最高"), Ui::Degrees(SocPeak(u.M))}};
        const Rect row = g.Row(36, 2);
        for (int i = 0; i < 4; ++i) {
            const Rect c = Gui::Cell(row, i, 4);
            g.Label(Rect{c.left, c.top, c.right, c.top + 14}, cells[i].Name, 10);
            g.Mono(Rect{c.left, c.top + 15, c.right, c.bottom}, cells[i].Value, roomy ? 17.0f : 14.0f, color::Display);
        }
    }

    // --- The six cards --------------------------------------------------------------------
    struct Tile { Rect Box, Extra; bool Clicked; };
    // The upper part of a card is one large switch. extra: the row at the bottom has a use of its own.
    static Tile Card(Ui& u, int index, const Rect& r, const ui::DotIcon& icon, const wchar_t* title, const std::wstring& state, const bool* on, bool enabled, uint32_t stateColor = color::Secondary, const wchar_t* why = nullptr)
    {
        Gui& g = u.G;
        Tile t = {r, Rect{r.left + 12, r.bottom - 38, r.right - 12, r.bottom - 10}, false};
        const Gui::Press p = g.Area(Gui::Id("tile", index), Rect{r.left, r.top, r.right, t.Extra.top - 2});
        t.Clicked = p.Clicked && enabled && on;
        if (!g.Visible(r)) return t;
        const bool lit = on && *on;
        g.Fill(r, on && enabled && (p.Hover || p.Held) ? color::Raised : color::Surface, ui::kRadiusCard);
        g.Frame(r, lit ? color::Muted : color::Border, ui::kRadiusCard);
        const Point c{r.left + 28, r.top + 28};
        g.Circle(c, 16, lit ? color::Display : color::Raised);
        g.Icon(c.x - 8.1f, c.y - 8.1f, icon, 1.8f, lit ? color::Bg : enabled ? color::Primary : color::Muted);
        if (on) g.Knob(ui::MakeRect(r.right - 12 - 44, r.top + 16, 44, 24), lit, enabled);
        g.Fit(Rect{r.left + 12, r.top + 50, r.right - 10, r.top + 68}, title, 13, enabled ? color::Display : color::Secondary, Align::Left, true);
        // why: the reason why it cannot be used now. It takes the place of the state and of the lower row.
        if (why) g.Text(Rect{r.left + 12, r.top + 69, r.right - 8, r.bottom - 4}, why, 10.5f, kAmber, Align::Left, false, true);
        else g.Fit(Rect{r.left + 12, r.top + 68, r.right - 10, r.top + 86}, state, 11.5f, stateColor);
        return t;
    }

    static void Quick(Ui& u)
    {
        Gui& g = u.G;
        Settings& s = u.S;
        const int perRow = g.Width() >= 560 ? 3 : 2;
        constexpr float kHeight = 128;
        Rect row = {};
        int shown = 0;
        const auto next = [&](bool last = false) {
            if (shown % perRow == 0) row = g.Row(kHeight, 8);
            (void)last;
            return Gui::Cell(row, shown++ % perRow, perRow, 8);
        };
        const Model& m = u.M;

        {   // 1: light
            const bool blocked = m.Flash.Connected && !m.TorchOn && LightBlock(s, m) != boost::Block::None, usable = m.Flash.Connected && !blocked;
            std::wstring state = u.Missing();
            if (usable) state = m.TorchOn ? Ui::Print(L"%lu mA \u00B7 %lu:%02lu", m.Flash.Lit() ? m.Flash.Status.CurrentMa : static_cast<ULONG>(s.Flash.Ma), m.Flash.Status.RemainingMs / 60000, m.Flash.Status.RemainingMs / 1000 % 60)
                                              : boost::LightTrouble(m.Flash.Status) != 0 ? u.L(L"Blocked", L"ブロック中") : Ui::Print(u.L(L"Off \u00B7 %d mA", L"オフ \u00B7 %d mA"), s.Flash.Ma);
            const Tile t = Card(u, 0, next(), ui::icon::Torch, u.L(L"Flashlight", L"ライト"), state, &m.TorchOn, usable, color::Secondary, blocked ? boost::Text(boost::Block::Share, u.Japanese) : nullptr);
            if (t.Clicked) u.Out.Flash = flash::Wish{m.TorchOn ? flash::Wish::Kind::Off : flash::Wish::Kind::Torch, s.Flash.Ma};
            int ma = s.Flash.Ma;
            if (!blocked && g.Bar(Gui::Id("torchbar"), t.Extra, &ma, flash::kTorchMin, flash::kTorchMax, flash::kTorchStep, m.TorchOn)) {
                s.Flash.Ma = ma;
                u.Changed();
                if (m.TorchOn) u.Out.Flash = flash::Wish{flash::Wish::Kind::Torch, ma};
            }
        }
        {   // 2: refresh rate
            const Tile t = Card(u, 1, next(), ui::icon::Refresh, u.L(L"Refresh rate", L"リフレッシュレート"), m.RateError != DISP_CHANGE_SUCCESSFUL ? u.L(L"Not accepted", L"変更できませんでした") : u.L(L"Built-in display", L"内蔵ディスプレイ"),
                                nullptr, !m.Display.Rates.empty(), m.RateError != DISP_CHANGE_SUCCESSFUL ? color::SignalText : color::Secondary);
            const std::wstring hz = m.Display.Hz ? std::to_wstring(m.Display.Hz) : L"--";
            g.Dots(t.Box.right - 14 - Gui::DotsWidth(hz, 2.6f), t.Box.top + 19, hz, 2.6f);
            u.RatePills("tilehz", t.Extra);
        }
        {   // 3: battery share
            const bool on = s.Port.Reverse, usable = u.ShareUsable();
            const ULONG blocker = m.Port.Status.ReverseBlocker;
            const boost::Block block = usable && !on ? ShareBlock(m) : boost::Block::None;
            const std::wstring state = !m.Port.Connected ? u.Missing() : !usable ? u.L(L"Needs EpiPmicGlink", L"EpiPmicGlink が必要") : on ? u.L(L"On \u00B7 5 W", L"オン \u00B7 5 W") : u.L(L"Off", L"オフ");
            const Tile t = Card(u, 2, next(), ui::icon::Share, u.L(L"Battery Share", L"バッテリーシェア"), state, &on, on || u.ShareAllowed(), on ? color::SignalText : color::Secondary, block != boost::Block::None ? boost::Text(block, u.Japanese) : nullptr);
            if (t.Clicked) { s.Port.Reverse = !on; u.SendPort(); }
            std::wstring extra;
            if (on && u.Has(EPIPORT_VALID_WIRELESS) && m.Port.Status.TxOn != 0) extra = Ui::Print(L"%.2f W", m.Port.Status.TxMv / 1000.0 * m.Port.Status.TxMa / 1000.0);
            else if (usable && !on) extra = ShortBlocker(u, blocker);
            if (block == boost::Block::None) g.Fit(t.Extra, extra, 11, on ? color::Display : color::Secondary);
        }
        const auto banner = [&] { if (s.Port.Reverse) (void)g.Banner(port::ShareWarning(u.Japanese)); };
        if (perRow == 3) banner();
        {   // 4: charge limit
            const bool on = s.Port.LimitOn, usable = m.Port.Connected;
            const std::wstring state = !usable ? u.Missing() : s.Port.Bypass ? u.L(L"Bypass is on", L"給電パススルー中") : on ? Ui::Print(u.L(L"Stops at %d%%", L"%d%% で停止"), s.Port.Limit) : Ui::Print(u.L(L"Off \u00B7 %d%%", L"オフ \u00B7 %d%%"), s.Port.Limit);
            const Tile t = Card(u, 3, next(), ui::icon::Battery, u.L(L"Charge limit", L"充電制限"), state, &on, usable, s.Port.Bypass ? kAmber : color::Secondary);
            if (t.Clicked) { s.Port.LimitOn = !on; u.SendPort(); }
            int limit = s.Port.Limit;
            if (g.Bar(Gui::Id("limitbar"), t.Extra, &limit, port::kLimitMin, port::kLimitMax, 5, on) && usable) { s.Port.Limit = limit; u.SendPort(); }
        }
        if (perRow == 2) banner();                                  // battery share is on the left of this row
        {   // 5: glyph
            const Tile t = Card(u, 4, next(), ui::icon::Glyph, u.L(L"Glyph LEDs", L"Glyph LED"), m.Glyph.Connected ? u.GlyphMode() : u.Missing(), &s.Glyph.On, m.Glyph.Connected);
            if (t.Clicked) { s.Glyph.On = !s.Glyph.On; u.Changed(); }
            if (g.Bar(Gui::Id("glyphbar"), t.Extra, &s.Glyph.Master, 0, 100, 5, s.Glyph.On)) u.Changed();
        }
        {   // 6: haptics
            const Tile t = Card(u, 5, next(), ui::icon::Vibrate, u.L(L"Haptics", L"ハプティクス"), !m.Haptics.Connected ? u.Missing() : s.Haptics.Enabled ? u.L(L"On", L"オン") : u.L(L"Paused", L"一時停止中"), &s.Haptics.Enabled, m.Haptics.Connected);
            if (t.Clicked) { s.Haptics.Enabled = !s.Haptics.Enabled; u.Changed(); }
            const bool touch = s.Haptics.Touch.On || s.Haptics.Keys.On;
            if (g.Button(Gui::Id("tiletouch"), Gui::Cell(t.Extra, 0, 2, 5), u.L(L"Touch", L"タッチ"), touch && s.Haptics.Enabled, m.Haptics.Connected && s.Haptics.Enabled, false, 12)) { s.Haptics.Touch.On = s.Haptics.Keys.On = !touch; u.Changed(); }
            if (g.Button(Gui::Id("tilemusic"), Gui::Cell(t.Extra, 1, 2, 5), u.L(L"Music", L"音楽"), s.Haptics.Music.On && s.Haptics.Enabled, m.Haptics.Connected && s.Haptics.Enabled, false, 12)) { s.Haptics.Music.On = !s.Haptics.Music.On; u.Changed(); }
        }
    }
    static std::wstring ShortBlocker(const Ui& u, ULONG reason)
    {
        switch (reason) {
        case EPIPORT_REVERSE_NONE: return u.L(L"Ready", L"使用できます");
        case EPIPORT_REVERSE_USB: return u.L(L"Unplug USB first", L"USB を抜くと使えます");
        case EPIPORT_REVERSE_WIRELESS: return u.L(L"Take it off the Qi pad", L"Qi 充電器から外してください");
        case EPIPORT_REVERSE_FLASH: return u.L(L"Rear flashlight is on", L"背面ライト点灯中");
        case EPIPORT_REVERSE_LOW_BATTERY: return u.L(L"Needs 25% battery", L"電池 25% 以上が必要");
        case EPIPORT_REVERSE_HOT_BATTERY:
        case EPIPORT_REVERSE_HOT_SOC: return u.L(L"Too warm now", L"本体が高温です");
        default: return u.L(L"Not available now", L"今は使えません");
        }
    }

    static void Cellular(Ui& u)
    {
        Gui& g = u.G;
        const sys::CellularInfo& c = u.M.Cellular;
        const bool registered = c.Present && (c.Registration == sys::RegState::Home || c.Registration == sys::RegState::Roaming || c.Registration == sys::RegState::Partner);
        std::wstring subtitle;
        uint32_t subColor = color::Secondary;
        if (u.M.CellularSwitching) {
            subtitle = u.L(L"Switching\u2026", L"切替中\u2026");
            subColor = kAmber;
        } else if (!c.Present) {
            subtitle = u.L(L"Modem not detected", L"モデム未検出");
        } else {
            if (!c.ProviderName.empty()) subtitle = c.ProviderName;
            else if (c.Registration == sys::RegState::Searching) subtitle = u.L(L"Searching\u2026", L"検索中\u2026");
            else if (c.Registration == sys::RegState::Denied) subtitle = u.L(L"Denied", L"圏外（拒否）");
            else if (c.Registration == sys::RegState::Deregistered) subtitle = u.L(L"No service", L"圏外");
            else subtitle = u.L(L"SIM ready", L"SIM 待機中");
            if (!c.DataClass.empty()) subtitle += L" \u00B7 " + c.DataClass;
            if (c.SignalPercent) subtitle += Ui::Print(L" \u00B7 %d%%", *c.SignalPercent);
            subColor = registered ? color::Success : color::Secondary;
        }

        const bool wide = g.Width() >= 520;
        const auto simButton = [&](int slot, const Rect& cell) {
            const wchar_t* label = slot == 0 ? L"SIM 1" : L"SIM 2";
            const bool on = c.Present && c.CurrentSlot == slot;
            const bool enabled = c.Present && c.SlotSwitchingSupported && c.SlotCount >= 2 &&
                                 c.SlotStates[slot] != sys::SimSlotState::Empty && !u.M.CellularSwitching;
            if (g.Button(Gui::Id("dashsim", slot), cell, label, on, enabled, false, 12) && !on) u.Out.SwitchSim = slot;
        };
        if (wide) {
            const Rect r = g.Row(42, 0);
            const Point center{r.left + 18, (r.top + r.bottom) / 2};
            g.Circle(center, 16, registered ? color::Display : color::Raised);
            g.Icon(center.x - 8.1f, center.y - 8.1f, ui::icon::Sim, 1.8f, registered ? color::Bg : c.Present ? color::Primary : color::Muted);
            const Rect pills{r.right - 160, (r.top + r.bottom) / 2 - 17, r.right, (r.top + r.bottom) / 2 + 17};
            g.Fit(Rect{r.left + 44, r.top + 2, pills.left - 10, r.top + 21}, c.CurrentSlot >= 0 ? Ui::Print(u.L(L"SIM %d active", L"SIM %d 使用中"), c.CurrentSlot + 1) : std::wstring(u.L(L"Dual-SIM", L"デュアル SIM")), 13, c.Present ? color::Display : color::Secondary, Align::Left, true);
            g.Fit(Rect{r.left + 44, r.top + 21, pills.left - 10, r.bottom - 1}, subtitle, 12, subColor);
            simButton(0, Gui::Cell(pills, 0, 2, 6));
            simButton(1, Gui::Cell(pills, 1, 2, 6));
        } else {
            const Rect top = g.Row(38, 8);
            const Point center{top.left + 16, (top.top + top.bottom) / 2};
            g.Circle(center, 15, registered ? color::Display : color::Raised);
            g.Icon(center.x - 8.1f, center.y - 8.1f, ui::icon::Sim, 1.8f, registered ? color::Bg : c.Present ? color::Primary : color::Muted);
            g.Fit(Rect{top.left + 40, top.top, top.right, top.top + 19}, c.CurrentSlot >= 0 ? Ui::Print(u.L(L"SIM %d active", L"SIM %d 使用中"), c.CurrentSlot + 1) : std::wstring(u.L(L"Dual-SIM", L"デュアル SIM")), 13, c.Present ? color::Display : color::Secondary, Align::Left, true);
            g.Fit(Rect{top.left + 40, top.top + 19, top.right, top.bottom}, subtitle, 11.5f, subColor);
            const Rect pills = g.Row(34, 0);
            simButton(0, Gui::Cell(pills, 0, 2, 6));
            simButton(1, Gui::Cell(pills, 1, 2, 6));
        }
    }

    static void Drivers(Ui& u)
    {
        Gui& g = u.G;
        const int devices[] = {sys::kDevPort, sys::kDevGlyph, sys::kDevHaptics, sys::kDevFlash, sys::kDevCamera, sys::kDevSensors, sys::kDevFingerprint, sys::kDevGpu};
        const int count = static_cast<int>(std::size(devices)), perRow = g.Width() >= 560 ? 4 : 2;
        Rect row = {};
        for (int i = 0; i < count; ++i) {
            if (i % perRow == 0) row = g.Row(34, 4);
            const Rect c = Gui::Cell(row, i % perRow, perRow);
            const sys::DeviceInfo& d = u.M.Devices.Devices[devices[i]];
            const sys::Health health = HealthOf(u.M, devices[i]);
            const wchar_t* label = devices[i] == sys::kDevGpu ? L"Epinephrine GPU"
                                 : devices[i] == sys::kDevFingerprint ? u.L(L"Fingerprint", L"指紋認証")
                                 : sys::kIds[devices[i]].Name;
            g.Circle({c.left + 5, c.top + 10}, 4, Ui::HealthColor(health));
            g.Fit(Rect{c.left + 17, c.top, c.right, c.top + 19}, label, 12.5f, health == sys::Health::Absent ? color::Secondary : color::Primary);
            g.Mono(Rect{c.left + 17, c.top + 18, c.right, c.bottom}, health == sys::Health::Online && !d.Version.empty() ? d.Version : u.HealthText(health), 10.5f, health == sys::Health::Fault ? color::SignalText : color::Secondary);
        }
        // The whole card leads to the details.
        const Rect card = g.Card();
        const Gui::Press p = g.Area(Gui::Id("drivercard"), card);
        if (g.Visible(card)) {
            if (p.Hover || p.Held) g.Frame(card, color::Secondary, ui::kRadiusCard);
            g.Text(Rect{card.right - 114, card.top + 14, card.right - 14, card.top + 32}, u.L(L"Details  \u203A", L"詳細  \u203A"), 12, p.Hover || p.Held ? color::Display : color::Secondary, Align::Right);
        }
        if (p.Clicked) u.Out.Tab = kDiagnostics;
    }
};

} // namespace app
} // namespace epi
