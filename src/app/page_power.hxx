// SPDX-License-Identifier: MIT
//
// Everything about power: battery, USB-C, charging, battery share, temperatures and history. The same
// functions as EpiPort Studio.
#pragma once
#include "ui.hxx"

namespace epi {
namespace app {

class PowerPage {
public:
    void Run(Ui& u)
    {
        Battery(u);
        Charging(u);
        Usb(u);
        Share(u);
        Thermal(u);
        Role(u);
        Level(u);
        Live(u);
        Diagnostics(u);
    }

private:
    using Metric = port::Metric;
    using Curve = port::Curve;
    using Ring = port::Ring;
    using Sample = port::Sample;
    using PowerState = port::PowerState;
    using Trouble = port::Trouble;
    using Dev = port::Dev;

    static constexpr const wchar_t* kNone = L"\u2013";

    static void Battery(Ui& u)
    {
        Gui& g = u.G;
        const EPIPORT_STATUS& s = u.PortStatus();
        g.Section(u.L(L"Battery", L"バッテリー"), 0);
        if (!u.M.Port.Connected) {
            u.NotConnected(u.M.Port.OldDriver ? u.L(L"Another version of EpiPort is installed. This program needs 1.0.0.7.", L"別のバージョンの EpiPort が入っています。1.0.0.7 が必要です。")
                                              : u.L(L"Install the EpiPort driver to see battery, charger and temperatures. The settings below are kept.", L"EpiPort ドライバーを入れると、電池・充電器・温度を表示できます。下の設定は保存されます。"));
            return;
        }
        const bool known = u.Has(EPIPORT_VALID_BATTERY), rate = u.Has(EPIPORT_VALID_RATE);
        const Rect row = g.Row(36, 10);
        g.Dots(row.left, row.top, known ? std::to_wstring(s.SocPct) + L"%" : L"--%", 5);
        const Ui::Status state = u.Battery();
        u.Badge(row.right, row.top + 6, state.Text, state.Color);
        g.Fit(g.Row(20, 4), u.Eta(), 13);
        u.Line(u.L(L"Power", L"電力"), rate ? Ui::Watts(s.RateMw) : kNone, color::Display);
        u.Line(u.L(L"Voltage / current", L"電圧 / 電流"), (known ? Ui::Print(L"%lu mV", s.VoltageMv) : kNone) + (rate ? Ui::Print(L" / %+ld mA", s.CurrentMa) : L""));
        u.Line(u.L(L"Temperature", L"温度"), u.Has(EPIPORT_VALID_TEMP) ? Ui::Degrees(static_cast<int16_t>(s.TempDeciC)) : kNone, u.Has(EPIPORT_VALID_TEMP) && s.TempDeciC > 450 ? color::SignalText : color::Primary);
        u.Line(u.L(L"Health", L"健全度"), known ? Ui::Print(L"%d%% (%lu / %lu mWh)", port::HealthPct(s), s.FullMwh, s.DesignMwh) : kNone);
        u.Line(u.L(L"Charge cycles", L"充電サイクル"), known ? std::to_wstring(s.CycleCount) : kNone);
        g.EndLines();
    }

    static void Charging(Ui& u)
    {
        Gui& g = u.G;
        port::Wish& w = u.S.Port;
        const bool usable = u.M.Port.Connected;
        g.Section(u.L(L"Charging", L"充電"), 1);
        if (u.Check("limit", u.L(L"Charge limit", L"充電の上限"), &w.LimitOn)) u.SendPort();
        SliderStyle percent = Ui::Unit(L"%", 5);
        percent.Mark = 80;
        if (g.Slider(Gui::Id("limitpct"), u.L(L"Stop at", L"停止する残量"), &w.Limit, port::kLimitMin, port::kLimitMax, percent)) u.SendPort();
        const wchar_t* const presets[] = {L"80%", L"90%", L"100%"};
        const int values[] = {80, 90, 100};
        const int on = w.LimitOn ? w.Limit == 80 ? 0 : w.Limit == 90 ? 1 : w.Limit == 100 ? 2 : -1 : -1;
        const int preset = u.Pick("limitpreset", presets, 3, on, 3, 36);
        if (preset >= 0) { w.Limit = values[preset]; w.LimitOn = true; u.SendPort(); }
        g.Note(Ui::Print(u.L(L"Stops at %d%% and goes on below %d%%.", L"%d%% で停止し、%d%% まで減ると再開します。"), w.Limit, w.Limit - 5));
        g.Divider();

        // Needs EpiPmicGlink, or a measured full scale.
        const bool current = usable && u.PortStatus().Blocked[EPIPORT_CAP_CURRENT] == 0;
        const wchar_t* const names[] = {u.L(L"Auto", L"自動"), u.L(L"Limited", L"制限する")};
        const Rect head = g.Row(20, 6);
        g.Fit(head, u.L(L"Charge current", L"充電電流"), 13);
        const int chosen = u.Pick("current", names, 2, w.CurrentOn ? 1 : 0, 2, 36, current || !usable);
        if (chosen >= 0 && (chosen == 1) != w.CurrentOn) { w.CurrentOn = chosen == 1; u.SendPort(); }
        const ULONG most = u.PortStatus().ChargeMaxMa;
        if (w.CurrentOn && (current || !usable)) {
            const int high = most >= 1000 ? static_cast<int>(std::min(most, static_cast<ULONG>(port::kCurrentMaxMa))) : port::kCurrentMaxMa;
            int ma = std::min(w.CurrentMa, high);
            if (g.Slider(Gui::Id("currentma"), u.L(L"At most", L"最大電流"), &ma, port::kCurrentMinMa, high, Ui::Unit(L" mA", 100))) { w.CurrentMa = std::clamp((ma + 50) / 100 * 100, port::kCurrentMinMa, high); u.SendPort(); }
        }
        if (usable && !current) g.Note(u.L(L"The current limit needs EpiPmicGlink.", L"電流の制限には EpiPmicGlink が必要です。"));
        else if (most != 0) g.Note(Ui::Print(u.L(L"Less heat, slower charging. Auto lets the battery take up to %lu mA.", L"発熱を抑え、ゆっくり充電します。「自動」では最大 %lu mA まで電池に入ります。"), most));
        else g.Note(u.L(L"Less heat, slower charging. Current into the battery.", L"発熱を抑え、ゆっくり充電します（電池に入る電流の上限）。"));
        g.Divider();

        bool bypass = w.Bypass;
        if (g.Toggle(Gui::Id("bypass"), g.Row(44, 4), u.L(L"Bypass charging", L"給電パススルー"), &bypass, usable || w.Bypass)) { w.Bypass = bypass; u.SendPort(); }
        g.Note(u.L(L"The phone runs from the charger and the battery rests at about 0 mA. Good for long games. Off again after a restart.",
                   L"充電器から直接給電し、電池はほぼ 0 mA で休ませます。長時間のゲームに。再起動するとオフに戻ります。"));
        Refusal(u, Trouble::Charge);
        g.Note(u.L(L"Protected by the driver: below 15% or 3550 mV it always charges.", L"ドライバーによる保護: 15% または 3550 mV を下回ると、必ず充電します。"), u.Flag(EPIPORT_FLAG_LOW_BATTERY) ? color::SignalText : color::Secondary);
    }

    static void Usb(Ui& u)
    {
        Gui& g = u.G;
        const EPIPORT_STATUS& s = u.PortStatus();
        g.Section(u.L(L"USB-C and wireless", L"USB-C・ワイヤレス"), 0);
        const wchar_t* const partners[] = {u.L(L"nothing", L"なし"), u.L(L"peripheral", L"周辺機器"), L"PC", u.L(L"charger", L"充電器"), u.L(L"accessory", L"アクセサリー"), u.L(L"unknown", L"不明")};
        const wchar_t* const types[] = {kNone, L"USB", L"BC 1.2", L"Type-C 1.5 A", L"Type-C 3 A", L"USB-PD", L"USB-PD PPS", u.L(L"OTG, phone supplies", L"OTG（スマホが給電）")};
        const wchar_t* const controller[] = {u.L(L"none", L"なし"), u.L(L"host", L"ホスト"), u.L(L"device", L"デバイス")};
        const bool usb = u.Has(EPIPORT_VALID_USB), replug = u.Flag(EPIPORT_FLAG_REPLUG);
        u.Line(u.L(L"Connected to", L"接続先"), replug ? u.L(L"not known yet", L"まだ不明") : usb && s.Partner < std::size(partners) ? partners[s.Partner] : kNone);
        u.Line(u.L(L"Charger type", L"充電器の種類"), usb && !replug && s.ChargerType < std::size(types) ? types[s.ChargerType] : kNone);
        u.Line(u.L(L"PD contract", L"PD 契約"), u.Has(EPIPORT_VALID_CONTRACT) ? Ui::PowerText(s.ContractMv, s.ContractMa) : kNone);
        const bool vbus = u.Has(EPIPORT_VALID_VBUS), wireless = u.Has(EPIPORT_VALID_WIRELESS) && s.WirelessOnline != 0;
        u.Line(L"VBUS", vbus ? Ui::Print(L"%.2f V", s.VbusMv / 1000.0) : kNone);
        u.Line(L"IBUS", vbus ? Ui::Print(L"%lu mA \u2014 %.1f W", s.IbusMa, s.VbusMv / 1000.0 * s.IbusMa / 1000.0) : kNone, vbus && s.IbusMa != 0 ? color::Display : color::Primary);
        u.Line(u.L(L"Qi input", L"Qi 受電"), wireless ? Ui::PowerText(s.WirelessMv, s.WirelessMa) : kNone, wireless ? color::Success : color::Primary);
        u.Line(u.L(L"USB role now", L"今の USB の役割"), u.Has(EPIPORT_VALID_ROLE) && s.UrsRole < std::size(controller) ? controller[s.UrsRole] : kNone);
        g.EndLines();
        if (replug) g.Note(u.L(L"Plug the cable in again to see what is connected.", L"ケーブルを挿し直すと、接続先が表示されます。"));
        if (u.M.Port.Connected && u.M.Port.UcsiFailed) g.Note(u.L(L"The USB-C controller did not answer.", L"USB-C コントローラーが応答しませんでした。"), color::SignalText);
        if (u.M.Port.Connected && !vbus) g.Note(u.L(L"VBUS, IBUS and Qi need EpiPmicGlink.", L"VBUS・IBUS・Qi の表示には EpiPmicGlink が必要です。"));
    }

    static void Share(Ui& u)
    {
        Gui& g = u.G;
        port::Wish& w = u.S.Port;
        const EPIPORT_STATUS& s = u.PortStatus();
        g.Section(u.L(L"Battery Share, 5 W reverse Qi", L"バッテリーシェア（5 W 逆充電）"), 1);
        const ULONG blocker = s.ReverseBlocker;
        bool share = w.Reverse;
        if (g.Toggle(Gui::Id("reverse"), g.Row(44, 4), u.L(L"Charge another device on the back", L"背面で他の機器を充電"), &share, w.Reverse || u.ShareAllowed())) { w.Reverse = share; u.SendPort(); }
        if (w.Reverse) (void)g.Banner(port::ShareWarning(u.Japanese));
        else if (u.M.Port.Connected && !u.ShareUsable()) g.Note(u.L(L"Needs EpiPmicGlink.", L"EpiPmicGlink が必要です。"));
        else if (u.M.Port.Connected && ShareBlock(u.M) != boost::Block::None) g.Note(boost::Text(ShareBlock(u.M), u.Japanese), kAmber);
        else if (u.M.Port.Connected && blocker != EPIPORT_REVERSE_NONE) g.Note(port::BlockerHint(blocker, u.Japanese), blocker == EPIPORT_REVERSE_USB || blocker == EPIPORT_REVERSE_WIRELESS ? color::SignalText : color::Secondary);
        if (u.Has(EPIPORT_VALID_WIRELESS) && s.TxOn != 0) {
            u.Line(u.L(L"Sending", L"送電"), Ui::PowerText(s.TxMv, s.TxMa), color::Display);
            u.Line(u.L(L"Partner / foreign object", L"相手の状態 / 異物検知"), std::to_wstring(s.TxStatus) + L" / " + std::to_wstring(s.TxFod));
            g.EndLines();
        }
        const std::wstring stopped = port::StopReason(s.LastReverseStop, u.Japanese);
        if (u.M.Port.Connected && !w.Reverse && !stopped.empty()) g.Note(u.L(L"Stopped: ", L"自動停止: ") + stopped, color::SignalText);
        Refusal(u, Trouble::Reverse);
        g.Note(u.L(L"Needs 25% and 3650 mV. Ends below 20%, above 45 \u00B0C (battery) or 85 \u00B0C (SoC), with a charger or in sleep.",
                   L"残量 25%・3650 mV 以上で使えます。20% 未満、電池 45 \u00B0C 超、SoC 85 \u00B0C 超、充電器の接続、スリープで自動的に止まります。"));
        g.Divider();
        u.Check("sharenotify", u.L(L"Notify when it starts or stops", L"開始・自動停止を通知"), &u.S.App.Notify);
    }

    static void Thermal(Ui& u)
    {
        Gui& g = u.G;
        const EPIPORT_THERMAL& t = u.M.Port.Thermal;
        g.Section(u.L(L"Temperatures", L"温度センサー"), 0);
        const int16_t battery = u.Has(EPIPORT_VALID_TEMP) ? static_cast<int16_t>(u.PortStatus().TempDeciC) : port::kNoTemperature;
        const struct { const wchar_t* Name; int16_t DeciC; bool Battery; } cells[] = {
            {L"CPU LITTLE", port::GroupDeciC(t, EPIPORT_GROUP_CPU_LITTLE), false}, {L"CPU BIG", port::GroupDeciC(t, EPIPORT_GROUP_CPU_BIG), false},
            {L"GPU", port::GroupDeciC(t, EPIPORT_GROUP_GPU), false},               {L"DDR", port::GroupDeciC(t, EPIPORT_GROUP_DDR), false},
            {u.L(L"CAMERA", L"カメラ"), port::GroupDeciC(t, EPIPORT_GROUP_CAMERA), false}, {u.L(L"VIDEO", L"ビデオ"), port::GroupDeciC(t, EPIPORT_GROUP_VIDEO), false},
            {u.L(L"MODEM", L"モデム"), port::GroupDeciC(t, EPIPORT_GROUP_MODEM), false},   {u.L(L"BATTERY", L"電池"), battery, true}};
        const int perRow = g.Width() >= 300 ? 4 : 2;
        Rect row = {};
        for (int i = 0; i < 8; ++i) {
            if (i % perRow == 0) row = g.Row(56, 6);
            const Rect c = Gui::Cell(row, i % perRow, perRow, 6);
            const uint32_t rgb = Heat(cells[i].DeciC, cells[i].Battery);
            g.Fill(c, color::Raised, ui::kRadiusControl);
            g.Label(Rect{c.left + 7, c.top + 7, c.right - 1, c.top + 21}, cells[i].Name, 9);
            g.Mono(Rect{c.left + 7, c.top + 22, c.right - 2, c.top + 42}, cells[i].DeciC == port::kNoTemperature ? std::wstring(kNone) : Ui::Print(L"%.1f\u00B0", cells[i].DeciC / 10.0), 15, rgb);
            const Rect track{c.left + 7, c.bottom - 9, c.right - 7, c.bottom - 6};
            g.Fill(track, color::Line2, 1.5f);
            if (cells[i].DeciC == port::kNoTemperature) continue;
            const float low = cells[i].Battery ? 150.0f : 250.0f, high = cells[i].Battery ? 500.0f : 1000.0f;
            const float part = std::clamp((static_cast<float>(cells[i].DeciC) - low) / (high - low), 0.03f, 1.0f);
            g.Fill(Rect{track.left, track.top, track.left + (track.right - track.left) * part, track.bottom}, rgb, 1.5f);
        }
        const Rect legend = g.Row(16, 6);
        const struct { const wchar_t* Text; uint32_t Color; } keys[] = {{u.L(L"cool", L"低い"), kBlue}, {u.L(L"warm", L"温かい"), kAmber}, {u.L(L"hot", L"熱い"), color::SignalText}};
        for (int i = 0; i < 3; ++i) {
            const Rect c = Gui::Cell(legend, i, 3);
            g.Circle({c.left + 4, c.top + 8}, 3.5f, keys[i].Color);
            g.Text(Rect{c.left + 13, c.top, c.right, c.bottom}, keys[i].Text, 11, color::Secondary);
        }
        if (u.M.Port.Connected && t.Valid == 0) g.Note(u.L(L"The temperatures of the SoC are not available.", L"SoC の温度は取得できません。"));
    }
    // Hot: where battery share ends, in the rules of the driver.
    static uint32_t Heat(int16_t deciC, bool battery)
    {
        if (deciC == port::kNoTemperature) return color::Secondary;
        return deciC > (battery ? 450 : 850) ? color::SignalText : deciC >= (battery ? 380 : 600) ? kAmber : kBlue;
    }

    static void Role(Ui& u)
    {
        Gui& g = u.G;
        port::Wish& w = u.S.Port;
        g.Section(u.L(L"USB-C role (OTG)", L"USB-C の役割（OTG）"), 1);
        const wchar_t* const names[] = {u.L(L"Auto", L"自動"), u.L(L"Host", L"ホスト"), u.L(L"Device", L"デバイス"), u.L(L"Default", L"標準")};
        const port::Role roles[] = {port::Role::Auto, port::Role::Host, port::Role::Device, port::Role::Default};
        int on = 0;
        for (int i = 0; i < 4; ++i) if (roles[i] == w.Usb) on = i;
        const int role = u.Pick("role", names, 4, on, 4);
        if (role >= 0) { w.Usb = roles[role]; u.SendPort(); }
        const wchar_t* const notes[] = {u.L(L"Host for sticks and keyboards, device at a PC, nothing at a charger.", L"USB メモリやキーボードならホスト、PC ならデバイスに切り替えます。"),
                                        u.L(L"Always host (OTG): sticks, keyboards, mice.", L"常にホスト（OTG）。USB メモリ、キーボード、マウス用。"),
                                        u.L(L"Always device: the phone is an accessory of a PC.", L"常にデバイス。PC の周辺機器として動作します。"),
                                        u.L(L"As Windows had it at the start.", L"Windows 起動時の設定のままにします。")};
        g.Note(notes[role >= 0 ? role : on]);
        if (w.Usb == port::Role::Auto && u.Check("hostonly", u.L(L"Host only: no device role at a PC", L"ホストのみ（PC につないでもデバイスにしない）"), &w.HostOnly)) u.SendPort();
        if (w.Usb == port::Role::Device || w.Usb == port::Role::Auto) g.Note(u.L(L"USB keyboards and mice stop working while the phone is not host.", L"ホストでない間は、USB のキーボードやマウスは使えません。"));
        Refusal(u, Trouble::Role);
    }

    static void Refusal(Ui& u, Trouble what)
    {
        const port::Snapshot& n = u.M.Port;
        if (n.Last != what) return;
        if (n.Why == Dev::UsbOn || n.Why == Dev::LightOn || n.Why == Dev::Unsure) {
            const boost::Block block = n.Why == Dev::UsbOn ? boost::Block::Usb : n.Why == Dev::LightOn ? boost::Block::Light : boost::Block::Unknown;
            if (block != ShareBlock(u.M)) u.G.Note(boost::Text(block, u.Japanese), color::SignalText);       // otherwise it stands there already
            return;
        }
        const std::wstring exact = what == Trouble::Reverse && n.Why != Dev::Denied ? port::BlockerHint(n.Status.ReverseRefused, u.Japanese) : L"";
        if (!exact.empty()) {
            // The same hint may stand there already.
            const bool light = n.Status.ReverseRefused == EPIPORT_REVERSE_FLASH && ShareBlock(u.M) == boost::Block::Light;
            if (n.Status.ReverseRefused != n.Status.ReverseBlocker && !light) u.G.Note(exact, color::SignalText);
            return;
        }
        u.G.Note(n.Why == Dev::Charging ? u.L(L"Not possible while a charger is connected.", L"充電器の接続中は使えません。")
                 : n.Why == Dev::Warm ? u.L(L"Not possible: the phone is too warm.", L"本体の温度が高いため使えません。")
                 : n.Why == Dev::LowBattery && what == Trouble::Reverse ? u.L(L"Not possible: the battery is below 25% or 3650 mV.", L"電池が 25% または 3650 mV を下回っているため使えません。")
                 : n.Why == Dev::LowBattery ? u.L(L"Not possible: the battery is below 15% or 3550 mV.", L"電池が 15% または 3550 mV を下回っているため使えません。")
                 : n.Why == Dev::Denied ? u.L(L"The driver blocks this. See Diagnostics below.", L"ドライバーが安全のため止めています。下の「診断」を見てください。")
                                        : u.L(L"The firmware did not do it. Nothing was changed.", L"ファームウェアが応答しませんでした。設定は変わっていません。"), color::SignalText);
    }

    // --- History --------------------------------------------------------------------------
    static std::wstring Clock(int64_t time)
    {
        const time_t t = static_cast<time_t>(time);
        tm local = {};
        return localtime_s(&local, &t) != 0 ? std::wstring(L"--:--") : Ui::Print(L"%02d:%02d", local.tm_hour, local.tm_min);
    }
    static std::wstring ValueText(Metric m, float value)
    {
        const double v = static_cast<double>(value);
        switch (m) {
        case Metric::Power: return Ui::Print(L"%+.2f W", v);
        case Metric::Current: return Ui::Print(L"%+.0f mA", v);
        case Metric::Voltage: return Ui::Print(L"%.0f mV", v);
        case Metric::Temperature: return Ui::Print(L"%.1f\u00B0C", v);
        default: return Ui::Print(L"%.0f%%", v);
        }
    }
    // A picked time stays until another one is picked, or until it leaves the picture.
    struct Pick { int64_t Time = 0; };
    void Plot(Ui& u, const char* id, const Ring& ring, Metric metric, int64_t span, int64_t gap, float low, float high, Pick* pick, float height)
    {
        Gui& g = u.G;
        const Rect frame = g.Row(height + 20, 4);
        const Rect plot{frame.left, frame.top + 4, frame.right - 40, frame.bottom - 20};
        const int64_t to = u.Time, from = to - span;
        const float w = plot.right - plot.left, h = plot.bottom - plot.top;
        // Temperature: the SoC, too, all on the same scale
        const bool several = metric == Metric::Temperature;
        const struct { Metric What; const wchar_t* Name; uint32_t Color; } series[] = {
            {metric, u.L(L"Battery", L"電池"), color::Display}, {Metric::Cpu, L"CPU", color::SignalText}, {Metric::Gpu, L"GPU", kAmber}, {Metric::Ddr, L"DDR", kBlue}};
        const size_t used = several ? std::size(series) : 1;
        Curve curves[std::size(series)];
        if (g.Target) for (size_t i = 0; i < used; ++i) curves[i] = MakeCurve(ring, series[i].What, from, to, static_cast<size_t>(std::max(20.0f, w / 2)), gap);
        const Curve& c = curves[0];
        const Gui::Press p = g.Area(Gui::Id(id), plot);
        if ((p.Hover || p.Held) && w > 0) pick->Time = from + static_cast<int64_t>(static_cast<double>((g.PointerX() - plot.left) / w) * static_cast<double>(span));
        if (pick->Time < from) pick->Time = 0;
        const Curve::Dot* picked = pick->Time ? Nearest(c, std::min(pick->Time, to)) : nullptr;
        const Sample* sample = picked ? &ring[picked->Index] : nullptr;

        if (metric != Metric::Level && c.Count) {               // its own range, with some room; power and current around zero
            const float room = std::max((c.Max - c.Min) * 0.12f, metric == Metric::Power ? 0.5f : metric == Metric::Temperature ? 0.5f : 20.0f);
            low = c.Min;
            high = c.Max;
            for (size_t i = 1; i < used; ++i) if (curves[i].Count) { low = std::min(low, curves[i].Min); high = std::max(high, curves[i].Max); }
            low -= room;
            high += room;
            if (metric == Metric::Power || metric == Metric::Current) { low = std::min(low, 0.0f); high = std::max(high, 0.0f); }
        }
        const auto X = [&](int64_t t) { return plot.left + static_cast<float>(static_cast<double>(t - from) / static_cast<double>(span)) * w; };
        const auto Y = [&](float v) { return plot.bottom - (v - low) / std::max(0.001f, high - low) * h; };
        if (g.Visible(frame) && g.Target) {
            for (int i = 0; i <= 4; ++i) {
                const float v = low + (high - low) * static_cast<float>(i) / 4, y = Y(v);
                g.Fill(Rect{plot.left, y, plot.right, y + 1}, color::Line);
                wchar_t t[16];
                swprintf_s(t, metric == Metric::Power || metric == Metric::Temperature ? L"%.1f" : L"%.0f", static_cast<double>(v));
                g.Mono(Rect{plot.right + 5, y - 7, frame.right + 4, y + 7}, t, 9.5f, color::Secondary);
            }
            if (low < 0 && high > 0) g.Fill(Rect{plot.left, Y(0) - 0.5f, plot.right, Y(0) + 0.5f}, color::Muted);
            for (int i = 0; i <= 2; ++i) {
                const float x = plot.left + w * static_cast<float>(i) / 2;
                g.Mono(Rect{i == 0 ? plot.left : x - 30, plot.bottom + 5, i == 0 ? plot.left + 60 : i == 2 ? plot.right : x + 30, plot.bottom + 18}, Clock(from + span * i / 2), 10, color::Secondary,
                       i == 0 ? Align::Left : i == 1 ? Align::Center : Align::Right);
            }
            for (size_t n = 0; n < used; ++n) {
                const std::vector<Curve::Dot>& dots = curves[n].Dots;
                for (size_t i = 0; i < dots.size(); ++i) {
                    const Curve::Dot& d = dots[i];
                    const Point to2{X(d.Time), Y(d.Value)};
                    const uint32_t rgb = several ? series[n].Color : Ui::StateColor(d.State);
                    if (d.Gap) { if (i + 1 == dots.size() || dots[i + 1].Gap) g.Circle(to2, 1.5f, rgb); continue; }
                    g.Target->DrawLine({X(dots[i - 1].Time), Y(dots[i - 1].Value)}, to2, g.Brush(rgb), 2);
                }
            }
            if (picked) {
                const float x = X(picked->Time);
                g.Fill(Rect{x - 0.5f, plot.top, x + 0.5f, plot.bottom}, color::Secondary);
                g.Circle({x, Y(picked->Value)}, 4.5f, color::Display);
            }
            if (c.Count < 2) g.Text(plot, u.L(L"Collecting data\u2026", L"データを集めています\u2026"), 13, color::Secondary, Align::Center);
        }
        const Rect read = g.Row(18, 6);
        if (sample && several) {
            g.Fit(read, Clock(sample->Time) + L"  " + Ui::Degrees(sample->DeciC) + L"  CPU " + Ui::Degrees(sample->Cpu) + L"  GPU " + Ui::Degrees(sample->Gpu) + L"  DDR " + Ui::Degrees(sample->Ddr), 12, color::Display, Align::Left, false, Font::Mono);
        } else if (sample) {
            const std::wstring text = Clock(sample->Time) + L"  " + std::to_wstring(sample->Soc) + L"%  " + Ui::Watts(sample->Mw) + L"  " + std::to_wstring(sample->Mv) + L" mV  " +
                                      ValueText(Metric::Temperature, ValueOf(*sample, Metric::Temperature));
            g.Fit(read, text, 12, color::Display, Align::Left, false, Font::Mono);
        } else {
            g.Fit(read, u.L(L"Tap the curve to read a time.", L"グラフをタップすると、その時刻の値を表示します。"), 12, color::Secondary);
        }
        if (metric == Metric::Level) return;
        const wchar_t* names[3] = {u.L(L"MIN", L"最小"), u.L(L"AVERAGE", L"平均"), u.L(L"MAX", L"最大")};
        if (several) {                                          // the legend as well
            const Rect head = g.Row(16, 2);
            for (int k = 0; k < 3; ++k) g.Label(Gui::Cell(head, k + 1, 4), names[k], 10);
            for (size_t i = 0; i < used; ++i) {
                const Rect row = g.Row(22, 2), name = Gui::Cell(row, 0, 4);
                const float middle = (row.top + row.bottom) / 2;
                g.Fill(Rect{name.left, middle - 1, name.left + 14, middle + 1}, series[i].Color);
                g.Text(Rect{name.left + 19, name.top, name.right, name.bottom}, series[i].Name, 12, color::Secondary);
                const float numbers[3] = {curves[i].Min, curves[i].Average, curves[i].Max};
                for (int k = 0; k < 3; ++k) g.Mono(Gui::Cell(row, k + 1, 4), curves[i].Count ? ValueText(metric, numbers[k]) : L"\u2013", 12);
            }
            return;
        }
        const Rect sum = g.Row(38, 4);
        const float numbers[3] = {c.Min, c.Average, c.Max};
        for (int i = 0; i < 3; ++i) {
            const Rect cell = Gui::Cell(sum, i, 3);
            g.Label(Rect{cell.left, cell.top, cell.right, cell.top + 14}, names[i], 10);
            g.Mono(Rect{cell.left, cell.top + 15, cell.right, cell.bottom}, c.Count ? ValueText(metric, numbers[i]) : L"\u2013", 14);
        }
    }
    void Level(Ui& u)
    {
        Gui& g = u.G;
        auto& graph = u.S.Graph;
        g.Section(u.L(L"Battery level", L"電池残量の履歴"), 0);
        const wchar_t* const spans[] = {L"1 h", L"6 h", L"24 h"};
        int span = graph.Hours == 1 ? 0 : graph.Hours == 6 ? 1 : 2;
        if (u.Choice("hours", spans, &span, 3, 34)) graph.Hours = span == 0 ? 1 : span == 1 ? 6 : 24;
        Plot(u, "level", u.M.History.Minutes(), Metric::Level, graph.Hours * 3600ll, 180, 0, 100, &levelPick_, 150);
        const Rect legend = g.Row(16, 4);
        const struct { PowerState State; const wchar_t* Text; } keys[] = {{PowerState::Charging, u.L(L"charging", L"充電")}, {PowerState::OnBattery, u.L(L"on battery", L"放電")}, {PowerState::Bypass, u.L(L"paused", L"停止・パススルー")}};
        for (int i = 0; i < 3; ++i) {
            const Rect c = Gui::Cell(legend, i, 3);
            g.Fill(Rect{c.left, c.top + 7, c.left + 14, c.top + 9}, Ui::StateColor(keys[i].State));
            g.Fit(Rect{c.left + 19, c.top, c.right, c.bottom}, keys[i].Text, 11, color::Secondary);
        }
    }
    void Live(Ui& u)
    {
        Gui& g = u.G;
        auto& graph = u.S.Graph;
        g.Section(u.L(L"Power and temperature, live", L"電力・温度のライブグラフ"), 1);
        const wchar_t* const windows[] = {u.L(L"5 min", L"5 分"), u.L(L"30 min", L"30 分")};
        int window = graph.Minutes == 5 ? 0 : 1;
        if (u.Choice("minutes", windows, &window, 2, 34)) graph.Minutes = window == 0 ? 5 : 30;
        const wchar_t* const metrics[] = {u.L(L"Power", L"電力"), u.L(L"Current", L"電流"), u.L(L"Voltage", L"電圧"), u.L(L"Temp", L"温度")};
        u.Choice("metric", metrics, &graph.Metric, 4, 34);
        Plot(u, "live", u.M.History.Live(), static_cast<Metric>(graph.Metric), graph.Minutes * 60ll, kLiveGap, 0, 1, &livePick_, 150);
        if (static_cast<Metric>(graph.Metric) == Metric::Temperature) g.Note(u.L(L"CPU, GPU, DDR: the hottest sensor of each.", L"CPU・GPU・DDR は最も熱いセンサーの値です。"));
        else if (graph.Metric != static_cast<int>(Metric::Voltage)) g.Note(u.L(L"Above zero: into the battery.", L"0 より上は電池への充電です。"));
    }

    static void Diagnostics(Ui& u)
    {
        Gui& g = u.G;
        const EPIPORT_STATUS& s = u.PortStatus();
        g.Section(u.L(L"Diagnostics", L"診断"), 0);
        u.Check("apply", u.L(L"Restore charge limit and USB role at start", L"起動時に充電上限と USB の役割を復元"), &u.S.App.Apply);
        if (!u.M.Port.Connected) return;
        const wchar_t* const caps[] = {u.L(L"Battery data", L"電池の情報"), u.L(L"Limit and bypass", L"上限・パススルー"), u.L(L"Current limit", L"電流の制限"), u.L(L"USB role", L"USB の役割"), u.L(L"USB role: auto", L"USB の役割: 自動"),
                                       u.L(L"SoC temperatures", L"SoC の温度"), u.L(L"Battery Share", L"バッテリーシェア")};
        for (size_t i = 0; i < std::size(caps); ++i) u.Line(caps[i], s.Blocked[i] == 0 ? L"SAFE" : Ui::Print(L"BLOCKED 0x%03lX", s.Blocked[i]), s.Blocked[i] == 0 ? color::Success : kAmber);
        u.Line(u.L(L"PMIC driver", L"PMIC ドライバー"), u.Flag(EPIPORT_FLAG_EPIPMIC) ? L"EpiPmicGlink" : L"qcpmicglink");
        u.Line(u.L(L"Requests / errors", L"リクエスト / エラー"), std::to_wstring(s.ReadRequests + s.WriteRequests) + L" / " + std::to_wstring(s.FailedRequests), s.FailedRequests ? kAmber : color::Primary);
        if (s.FailedRequests) u.Line(u.L(L"Last error", L"最後のエラー"), Ui::Print(L"0x%08lX / 0x%08lX", static_cast<unsigned long>(s.LastStatus), s.LastCode), kAmber);
        g.EndLines();
    }

public:
    static constexpr int64_t kLiveGap = 75;     // in the background a sample comes every 30 seconds

private:
    Pick levelPick_, livePick_;
};

} // namespace app
} // namespace epi
