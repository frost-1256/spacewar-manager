// SPDX-License-Identifier: MIT
//
// Display, sensors, maintenance, and the settings of this program.
#pragma once
#include "ui.hxx"

namespace epi {
namespace app {

class SystemPage {
public:
    void Run(Ui& u)
    {
        Display(u);
        Program(u);
        Sensors(u);
        TouchWake(u);
        Fingerprint(u);
        Maintenance(u);
        About(u);
    }

private:
    static void Display(Ui& u)
    {
        Gui& g = u.G;
        const sys::DisplayInfo& d = u.M.Display;
        g.Section(u.L(L"Display and GPU", L"ディスプレイ・GPU"), 0);
        const Rect row = g.Row(30, 10);
        g.Dots(row.left, row.top, d.Hz ? std::to_wstring(d.Hz) + L" HZ" : L"-- HZ", 4);
        const wchar_t* const names[] = {L"60 Hz", L"90 Hz", L"120 Hz"};
        const Rect pills = g.Row(44, 8);
        for (int i = 0; i < 3; ++i) {
            const bool possible = sys::RateFor(d.Rates, sys::kRates[i]) != 0, on = sys::SameRate(u.M.WantedHz != 0 ? u.M.WantedHz : d.Hz, sys::kRates[i]);
            if (g.Button(Gui::Id("hz", i), Gui::Cell(pills, i, 3, 6), names[i], on, possible) && !on) u.Out.Hz = sys::kRates[i];
        }
        u.RateNote();
        if (!d.Rates.empty() && (sys::RateFor(d.Rates, 60) == 0 || sys::RateFor(d.Rates, 90) == 0 || sys::RateFor(d.Rates, 120) == 0)) g.Note(u.L(L"Gray: the display driver does not offer this rate.", L"灰色: ディスプレイドライバーが対応していないレートです。"));
        u.Line(u.L(L"Resolution", L"解像度"), d.Width ? Ui::Print(L"%d \u00D7 %d", d.Width, d.Height) : std::wstring(L"\u2013"));
        u.Line(u.L(L"Scale", L"拡大率"), Ui::Print(L"%d%% (%d DPI)", d.Dpi * 100 / 96, d.Dpi));
        u.Line(u.L(L"Adapter", L"アダプター"), d.Adapter.empty() ? std::wstring(L"\u2013") : d.Adapter);
        g.EndLines();
    }

    static void Sensors(Ui& u)
    {
        Gui& g = u.G;
        g.Section(u.L(L"Sensors and rotation", L"センサー・画面回転"), 0);
        for (const int index : {static_cast<int>(sys::kDevSensorRpc), static_cast<int>(sys::kDevSensors)}) {
            const sys::DeviceInfo& d = u.M.Devices.Devices[index];
            const Rect r = g.Row(44, 6);
            g.Circle({r.left + 5, r.top + 13}, 4, Ui::HealthColor(d.State));
            g.Text(Rect{r.left + 18, r.top + 2, r.right - 90, r.top + 23}, sys::kIds[index].Name, 13);
            g.Fit(Rect{r.left + 18, r.top + 22, r.right, r.bottom}, d.Instance.empty() ? std::wstring(sys::kIds[index].Hardware[0]) : d.Instance + L"  " + d.Version, 11, color::Secondary, Align::Left, false, Font::Mono);
            g.Mono(Rect{r.right - 90, r.top + 2, r.right, r.top + 23}, d.State == sys::Health::Fault ? Ui::Print(u.L(L"Code %lu", L"コード %lu"), d.Problem) : u.HealthText(d.State), 12, Ui::HealthColor(d.State), Align::Right);
        }
        g.Divider();
        bool on = u.M.Rotation == sys::Rotation::On;
        if (u.M.Rotation == sys::Rotation::Unknown) g.Note(u.L(L"Windows has no setting for automatic rotation yet.", L"Windows に自動回転の設定がまだありません。"));
        else if (u.M.Elevated) {
            if (g.Toggle(Gui::Id("rotation"), g.Row(44, 4), u.L(L"Automatic rotation", L"画面の自動回転"), &on)) u.Out.Rotation = on;
        } else u.Line(u.L(L"Automatic rotation", L"画面の自動回転"), on ? u.L(L"on", L"オン") : u.L(L"off", L"オフ"), on ? color::Success : color::Primary);
        if (u.M.RotationFailed) g.Note(u.L(L"Windows did not accept the change.", L"設定を変更できませんでした。"), color::SignalText);
        if (!u.M.Elevated) {
            g.EndLines();
            if (g.Button(Gui::Id("displaysettings"), g.Row(44), u.L(L"Change in Display settings", L"「ディスプレイ」設定で変更"))) u.Out.OpenDisplay = true;
        }
    }

    static void TouchWake(Ui& u)
    {
        Gui& g = u.G;
        g.Section(u.L(L"Touch wake", L"タッチ復帰"), 1);
        (void)u.Check("dt2w", u.L(L"Double-tap to wake", L"ダブルタップで画面を起こす"), &u.S.Touch.DoubleTapToWake);
        (void)u.Check("pocketguard", u.L(L"Prevent pocket mistouches (proximity)", L"近接センサーでポケット誤動作を防止"), &u.S.Touch.ProximityPocketGuard, u.S.Touch.DoubleTapToWake);
        if (u.M.Touch.Connected) {
            const FT3680_STATUS& st = u.M.Touch.Status;
            u.Line(u.L(L"Status", L"状態"), Ui::Print(u.L(L"Wakes: %lu  Blocked: %lu", L"復帰: %lu  防止: %lu"), st.WakeCount, st.PocketBlockedCount));
            g.EndLines();
        } else {
            g.Note(u.L(L"Requires FT3680Touch 24.0.0.5", L"FT3680Touch 24.0.0.5 が必要"), color::Secondary);
        }
    }

    static void Fingerprint(Ui& u)
    {
        Gui& g = u.G;
        const Model& m = u.M;
        g.Section(u.L(L"Fingerprint", L"指紋認証"), 0);
        const sys::DeviceInfo& d = m.Devices.Devices[sys::kDevFingerprint];
        const Rect r = g.Row(44, 6);
        g.Circle({r.left + 5, r.top + 13}, 4, Ui::HealthColor(d.State));
        g.Text(Rect{r.left + 18, r.top + 2, r.right - 90, r.top + 23}, sys::kIds[sys::kDevFingerprint].Name, 13);
        g.Fit(Rect{r.left + 18, r.top + 22, r.right, r.bottom}, d.Instance.empty() ? std::wstring(sys::kIds[sys::kDevFingerprint].Hardware[0]) : d.Instance + L"  " + d.Version, 11, color::Secondary, Align::Left, false, Font::Mono);
        g.Mono(Rect{r.right - 90, r.top + 2, r.right, r.top + 23}, d.State == sys::Health::Fault ? Ui::Print(u.L(L"Code %lu", L"コード %lu"), d.Problem) : u.HealthText(d.State), 12, Ui::HealthColor(d.State), Align::Right);
        g.Divider();
        if (m.Platform.Known) {
            const auto service = [&](const wchar_t* name, const std::optional<DWORD>& state) {
                const bool running = state && *state == SERVICE_RUNNING;
                const std::wstring text = !state ? u.L(L"Not installed", L"未導入")
                                        : running ? u.L(L"Running", L"動作中")
                                                  : u.L(L"Stopped", L"停止中");
                u.Line(name, text, running ? color::Success : !state ? color::Muted : kAmber);
            };
            service(L"WbioSrvc", m.Platform.WbioSrvcState);
            service(L"SpacewarFodOverlay", m.Platform.FodOverlayState);
            g.EndLines();
        } else {
            g.Note(u.L(L"Open Diagnostics to check Windows Hello and FOD overlay status.", L"Windows Hello と FOD オーバーレイの状態は「診断」タブで確認できます。"));
        }
        if (g.Button(Gui::Id("signinsettings"), g.Row(44), u.L(L"Open Sign-in options", L"「サインイン オプション」を開く"))) u.Out.OpenSignIn = true;
    }

    void Maintenance(Ui& u)
    {
        Gui& g = u.G;
        g.Section(u.L(L"Maintenance", L"メンテナンス"), 1);
        u.RestartDwm("dwm", &sure_, u.L(L"Refresh desktop (restart DWM)", L"デスクトップを更新（DWM 再起動）"));
        g.Note(u.L(L"Helps when windows are drawn wrong. Windows asks for administrator rights.", L"ウィンドウの表示が崩れたときに使います。管理者の許可が必要です。"));
        if (g.Button(Gui::Id("rescan"), g.Row(40), u.L(L"Look for drivers again", L"ドライバーを再検出"))) u.Out.Rescan = true;
    }

    static void Program(Ui& u)
    {
        Gui& g = u.G;
        const Model& m = u.M;
        g.Section(u.L(L"App", L"アプリ"), 1);
        const wchar_t* const names[] = {u.L(L"System", L"システム"), L"English", L"日本語"};
        (void)u.Choice("language", names, &u.S.App.Language);
        bool start = m.AutoStart;
        if (g.Toggle(Gui::Id("autostart"), g.Row(44, 4), u.L(L"Start with Windows, in the background", L"Windows 起動時に自動起動（バックグラウンド）"), &start)) u.Out.AutoStart = start;
        if (m.AutoStartFailed) g.Note(u.L(L"Windows did not accept the change.", L"設定を変更できませんでした。"), color::SignalText);
        (void)u.Check("tray", u.L(L"Close and minimize to the tray", L"閉じる・最小化でトレイに常駐"), &u.S.App.Tray);
        (void)u.Check("notify", u.L(L"Notifications", L"通知"), &u.S.App.Notify);
        g.Divider();
        if (g.Button(Gui::Id("legacy"), g.Row(44, 8), u.L(L"Disable autostart of the old Studio apps", L"旧 Studio アプリの自動起動を解除"), false, m.Legacy != 0)) u.Out.DropLegacy = true;
        g.Note(m.Legacy != 0 ? u.L(L"Autostart is still on for: ", L"自動起動がオンのアプリ: ") + Names(m.Legacy) : std::wstring(u.L(L"EpiPort, EpiGlyph and EpiHaptics Studio do not start with Windows.", L"EpiPort・EpiGlyph・EpiHaptics Studio は自動起動しません。")), m.Legacy != 0 ? kAmber : color::Secondary);
        if (m.Studios != 0) g.Note(u.L(L"Running now: ", L"起動中: ") + Names(m.Studios) + u.L(L". Exit it, two apps on one driver get in each other's way.", L"。同じドライバーを取り合うため、終了してください。"), color::SignalText);
        const Rect leave = g.Row(48);
        if (g.Button(Gui::Id("hide"), Gui::Cell(leave, 0, 2), u.L(L"Hide to tray", L"トレイへ隠す"))) u.Out.Hide = true;
        if (g.Button(Gui::Id("exit"), Gui::Cell(leave, 1, 2), u.L(L"Quit", L"終了"))) u.Out.Exit = true;
        g.Note(u.L(L"After Quit the charge limit, bypass and USB role stay on in the driver until Windows restarts. Lights and haptics of this app stop.", L"終了しても、充電上限・パススルー・USB の役割は Windows の再起動までドライバーで有効です。ライトと振動は止まります。"));
    }
    static std::wstring Names(uint32_t bits)
    {
        std::wstring text;
        for (int i = 0; i < ui::kLegacyCount; ++i) if ((bits >> i & 1) != 0) text += (text.empty() ? L"" : L", ") + std::wstring(ui::kLegacyValues[i]);
        return text;
    }

    static void About(Ui& u)
    {
        Gui& g = u.G;
        g.Section(u.L(L"About", L"このアプリについて"), 0);
        u.Line(L"Spacewar Manager", kVersion);
        g.EndLines();
        g.Note(u.L(L"Independent open-source software, MIT license. Not made or endorsed by Nothing.", L"独立したオープンソースソフトウェア（MIT ライセンス）。Nothing 社の製品ではありません。"));
        g.Note(u.L(L"Keys: arrows for one step, Page Up/Down for ten, on the last slider. Tap a number to type it.", L"キー操作: 最後に触ったスライダーを矢印で 1 段、PageUp/Down で 10 段動かせます。数字をタップすると直接入力できます。"));
    }

    bool sure_ = false;
};

} // namespace app
} // namespace epi
