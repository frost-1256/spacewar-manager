// SPDX-License-Identifier: MIT
//
// The state of every driver and of the settings of Windows that they need.
#pragma once
#include "health.hxx"

namespace epi {
namespace app {

class DiagnosticsPage {
public:
    void Run(Ui& u)
    {
        const HealthReport r = Doctor(u.M, u.Japanese).Run();
        Summary(u, r);
        Drivers(u, r);
        Live(u);
        Checks(u, r);
    }

private:
    static uint32_t Color(Grade g) { return g == Grade::Ok ? color::Success : g == Grade::Warn ? kAmber : g == Grade::Error ? color::SignalText : color::Muted; }

    static void Summary(Ui& u, const HealthReport& r)
    {
        Gui& g = u.G;
        const Model& m = u.M;
        const bool known = m.Scanned && m.Platform.Known;
        const Grade worst = known ? r.Worst() : Grade::Unknown;
        g.Section(u.L(L"Overall health", L"総合ヘルス"), 0);
        const std::wstring score = known ? std::to_wstring(r.Ok()) + L"/" + std::to_wstring(r.Total()) : L"--/--";
        const std::wstring word = !known ? u.L(L"CHECKING", L"診断中") : worst == Grade::Ok ? L"OK" : worst == Grade::Warn ? u.L(L"WARNING", L"注意") : u.L(L"ERROR", L"異常");
        const float pitch = std::min(7.0f, (g.Width() - 90) / (static_cast<float>(score.size()) * 6 - 1));
        const Rect top = g.Row(7 * pitch, 14);
        g.Dots(top.left, top.top, score, pitch, known ? Color(worst) : color::Secondary);
        (void)u.Badge(top.right, top.top, word, known ? Color(worst) : color::Secondary);

        const Rect counts = g.Row(40, 8);
        const struct { const wchar_t* Name; int Value; Grade Is; } cells[3] = {{u.L(L"GOOD", L"正常"), r.Ok(), Grade::Ok}, {u.L(L"WARNING", L"注意"), r.Warn(), Grade::Warn}, {u.L(L"ERROR", L"異常"), r.Error(), Grade::Error}};
        for (int i = 0; i < 3; ++i) {
            const Rect c = Gui::Cell(counts, i, 3);
            g.Label(Rect{c.left, c.top, c.right, c.top + 14}, cells[i].Name, 10);
            g.Dots(c.left, c.top + 18, known ? std::to_wstring(cells[i].Value) : L"-", 3, !known || cells[i].Value == 0 ? color::Muted : Color(cells[i].Is));
        }
        u.Line(u.L(L"Drivers / system", L"ドライバー / システム"), known ? Ui::Print(L"%d/%d \u00B7 %d/%d", r.Driver.Ok, r.Driver.Total(), r.System.Ok, r.System.Total()) : std::wstring(L"\u2013"));
        const time_t t = static_cast<time_t>(m.Platform.At);
        tm local = {};
        u.Line(u.L(L"Last check", L"最終診断"), known && localtime_s(&local, &t) == 0 ? Ui::Print(L"%02d:%02d:%02d", local.tm_hour, local.tm_min, local.tm_sec) : std::wstring(L"\u2013"));
        g.EndLines();
        const Rect row = g.Row(44);
        if (g.Button(Gui::Id("diagnose"), Gui::Cell(row, 0, 2), m.Diagnosing ? u.L(L"Checking\u2026", L"診断中\u2026") : u.L(L"Check again", L"再診断"), true, !m.Diagnosing)) u.Out.Diagnose = true;
        if (g.Button(Gui::Id("copy"), Gui::Cell(row, 1, 2), m.Copied > 0 ? u.L(L"Copied", L"コピーしました") : u.L(L"Copy report", L"レポートをコピー"), false, known)) u.Out.Copy = ReportText(m, u.Japanese);
        g.Note(m.Copied < 0 ? u.L(L"The clipboard is in use by another program. Try again.", L"クリップボードを使用できませんでした。もう一度お試しください。") : u.L(L"The report has no names, addresses or paths of this device.", L"レポートに、ユーザー名・IP アドレス・ファイルの場所は含まれません。"),
               m.Copied < 0 ? color::SignalText : color::Secondary);
    }

    static void Item(Ui& u, const HealthItem& h, bool last)
    {
        Gui& g = u.G;
        const Rect head = g.Row(20, 1);
        const uint32_t rgb = Color(h.Is);
        const float middle = (head.top + head.bottom) / 2;
        g.Circle({head.left + 5, middle}, 4, rgb);
        const std::wstring badge = h.Is == Grade::Skipped ? u.L(L"NOT USED", L"未導入") : h.Is == Grade::Error && h.Problem ? Ui::Print(L"ERR %lu", h.Problem) : std::wstring(GradeName(h.Is));
        const Font font = Gui::Plain(badge) ? Font::Mono : Font::Sans;
        const float width = g.TextWidth(badge, 10.5f, false, font) + 14;
        const Rect box{head.right - width, middle - 8.5f, head.right, middle + 8.5f};
        if (g.Visible(head)) {
            g.Fill(box, rgb, 4, h.Is == Grade::Unknown || h.Is == Grade::Skipped ? 0.25f : 0.16f);
            g.Mono(box, badge, 10.5f, h.Is == Grade::Unknown || h.Is == Grade::Skipped ? color::Secondary : rgb, Align::Center);
        }
        float right = box.left - 8;
        if (!h.Version.empty()) {
            const float room = g.TextWidth(h.Version, 11, false, Font::Mono);
            g.Mono(Rect{right - room, head.top, right, head.bottom}, h.Version, 11, color::Secondary, Align::Right);
            right -= room + 8;
        }
        g.Fit(Rect{head.left + 18, head.top, right, head.bottom}, h.Name, 13, h.Is == Grade::Skipped ? color::Secondary : color::Primary);
        const float room = head.right - head.left - 18, height = g.TextHeight(h.Note, 11.5f, room);
        const Rect note = g.Row(height + 1, last ? 8.0f : 9.0f);
        g.Text(Rect{note.left + 18, note.top, note.right, note.bottom}, h.Note, 11.5f, h.Is == Grade::Warn || h.Is == Grade::Error ? rgb : color::Secondary, Align::Left, false, true);
        if (!last) g.Divider();
    }

    static void Drivers(Ui& u, const HealthReport& r)
    {
        Gui& g = u.G;
        g.Section(u.L(L"Driver status", L"ドライバー状態"), 1);
        for (size_t i = 0; i < r.Drivers.size(); ++i) {
            const bool core = Doctor::Core(r.Drivers[i].Id), first = i == 0 || core != Doctor::Core(r.Drivers[i - 1].Id);
            if (first && i != 0) (void)g.Row(8, 0);
            if (first) g.Label(g.Row(14, 8), core ? u.L(L"HARDWARE", L"本体ハードウェア") : u.L(L"OPEN-SOURCE DRIVERS", L"オープンソースドライバー"), 10);
            Item(u, r.Drivers[i], i + 1 == r.Drivers.size() || Doctor::Core(r.Drivers[i + 1].Id) != core);
        }
    }

    static void Live(Ui& u)
    {
        Gui& g = u.G;
        const Model& m = u.M;
        g.Section(u.L(L"Live from the drivers", L"ライブ診断"), 0);
        struct Tile { const wchar_t* Name; bool On; struct { const wchar_t* Name; std::wstring Value; bool Bad; } Lines[4]; };
        const EPIPORT_STATUS& p = m.Port.Status;
        const int safe = static_cast<int>(std::count(std::begin(p.Blocked), std::end(p.Blocked), 0ul));
        const led::Snapshot& n = m.Glyph;
        const EPIFLASH_STATUS& f = m.Flash.Status;
        const Doctor doctor(m, u.Japanese);
        const uint32_t i2c = Doctor::GlyphErrors(n);
        const std::wstring none = L"\u2013";
        const Tile tiles[4] = {
            {L"EpiPort", m.Port.Connected, {{u.L(L"Requests", L"リクエスト"), std::to_wstring(p.ReadRequests + p.WriteRequests), false}, {u.L(L"Errors", L"エラー"), std::to_wstring(p.FailedRequests), p.FailedRequests != 0},
                                           {L"PMIC", (p.Flags & EPIPORT_FLAG_EPIPMIC) != 0 ? L"EpiPmic" : L"qcpmic", false}, {L"SAFE", Ui::Print(L"%d/%d", safe, static_cast<int>(EPIPORT_CAPS)), false}}},
            {L"EpiGlyph", n.Connected, {{u.L(L"I2C errors", L"I2C エラー"), std::to_wstring(i2c), i2c != 0}, {u.L(L"Chip", L"チップ"), n.Status.Ready ? Ui::Print(L"0x%02X", n.Status.ChipId) : std::wstring(u.L(L"silent", L"応答なし")), !n.Status.Ready},
                                       {L"GCCR", std::to_wstring(n.LiveCurrents ? n.Currents.Current : n.Status.Current), false}, {u.L(L"Frame", L"フレーム"), n.Diagnostics ? Ui::Print(L"%.1f ms", n.Diagnostics->LastFrameUs / 1000.0) : none, false}}},
            {L"EpiHaptics", m.Haptics.Connected, {{u.L(L"Heat", L"発熱"), Ui::Print(L"%u%%", m.Haptics.Heat), m.Haptics.Heat > 85}, {u.L(L"Played", L"再生"), std::to_wstring(m.Haptics.Status.Plays), false},
                                                 {u.L(L"Errors", L"エラー"), std::to_wstring(m.Haptics.Status.BusErrors), m.Haptics.Status.BusErrors != 0}, {L"Watchdog", std::to_wstring(m.Haptics.Status.WatchdogStops), m.Haptics.Status.WatchdogStops != 0}}},
            {L"EpiFlash", m.Flash.Connected, {{u.L(L"Light", L"ライト"), f.Mode == EPIFLASH_MODE_TORCH ? Ui::Print(L"%lu mA", f.CurrentMa) : std::wstring(u.L(L"off", L"消灯")), false}, {u.L(L"Fault", L"異常"), f.LastFault ? Ui::Print(L"0x%lX", f.LastFault) : std::wstring(u.L(L"none", L"なし")), f.LastFault != 0},
                                             {u.L(L"Used", L"点灯回数"), std::to_wstring(f.Lights), false}, {u.L(L"Errors", L"エラー"), std::to_wstring(f.BusErrors), f.BusErrors != 0}}}};
        Rect row = {};
        for (int i = 0; i < 4; ++i) {
            if (i % 2 == 0) row = g.Row(114, 8);
            const Rect c = Gui::Cell(row, i % 2, 2);
            const Tile& t = tiles[i];
            g.Fill(c, color::Raised, ui::kRadiusControl);
            g.Circle({c.left + 13, c.top + 16}, 3.5f, t.On ? color::Success : color::Muted);
            g.Text(Rect{c.left + 24, c.top + 7, c.right - 4, c.top + 25}, t.Name, 12.5f, t.On ? color::Display : color::Secondary, Align::Left, true);
            if (!t.On) { g.Fit(Rect{c.left + 10, c.top + 34, c.right - 6, c.bottom - 8}, u.Missing(), 12, color::Secondary, Align::Center); continue; }
            for (int k = 0; k < 4; ++k) {
                const Rect line = ui::MakeRect(c.left + 10, c.top + 30 + 19 * static_cast<float>(k), c.right - c.left - 20, 18);
                const float left = std::min(g.TextWidth(t.Lines[k].Name, 11) + 1, (line.right - line.left) * 0.6f);
                g.Fit(Rect{line.left, line.top, line.left + left, line.bottom}, t.Lines[k].Name, 11, color::Secondary);
                g.Fit(Rect{line.left + left + 4, line.top, line.right, line.bottom}, t.Lines[k].Value, 11.5f, t.Lines[k].Bad ? kAmber : color::Primary, Align::Right, false, Gui::Plain(t.Lines[k].Value) ? Font::Mono : Font::Sans);
            }
        }
        g.Note(u.L(L"Counted since the drivers were started. Renewed every one or two seconds.", L"ドライバーの起動からの累計です。1〜2 秒ごとに更新します。"));
    }

    void Checks(Ui& u, const HealthReport& r)
    {
        Gui& g = u.G;
        const Model& m = u.M;
        g.Section(u.L(L"System and safety", L"システムヘルス"), 0);
        for (size_t i = 0; i < r.Checks.size(); ++i) {
            const Check check = static_cast<Check>(r.Checks[i].Id);
            const bool showGuard = check == Check::AutoGuard && ShowSensorGuardAction(m.Platform);
            const bool guardFeedback = check == Check::AutoGuard && m.Guard.Result != sys::GuardActionResult::None;
            const bool more = showGuard || guardFeedback || check == Check::Dwm;
            Item(u, r.Checks[i], more || i + 1 == r.Checks.size());
            if (check == Check::Dwm) { u.RestartDwm("healthdwm", &sure_, u.L(L"Restart DWM", L"DWM 再起動")); g.Divider(); }
            if (!showGuard && !guardFeedback) continue;
            if (showGuard) {
                const bool bootGuard = SensorGuardRunningBootGuard(m.Platform);
                const bool enabled = CanResetSensorGuard(m.Platform, m.Elevated) && !m.Diagnosing;
                const Rect btn = g.Row(44, 8);
                const wchar_t* label = !m.Elevated
                    ? u.L(L"      Reset AutoGuard & Start", L"      AutoGuard リセット＆開始")
                    : u.L(L"Reset AutoGuard & Start", L"AutoGuard リセット＆開始");
                if (g.Button(Gui::Id("guard"), btn, label, false, enabled)) u.Out.ClearGuard = true;
                if (!m.Elevated && g.Visible(btn)) {
                    const float fullW = g.TextWidth(label, 13);
                    const float shieldX = std::max(btn.left + 12.0f, (btn.left + btn.right - fullW) / 2.0f);
                    g.Icon(shieldX, (btn.top + btn.bottom) / 2.0f - 8.1f, ui::icon::Shield, 1.8f, enabled ? color::Primary : color::Muted);
                }
                g.Note(bootGuard ? u.L(L"EpiSensorRpc is running its startup guard and clears it automatically after a healthy minute.", L"EpiSensorRpc は起動時ガード監視中です。正常なら約 1 分後に自動で解除されます。")
                       : !m.Elevated ? (!m.Platform.SensorRpcState && m.Platform.UptimeSeconds < 70
                                        ? u.L(L"Opens UAC to clear AutoGuard and start EpiSensorRpc without restarting Windows (during the first minute after boot, startup guard may still clear on its own).", L"管理者確認（UAC）を開き、Windows を再起動せずに AutoGuard をリセットして EpiSensorRpc を開始します（起動後約 1 分間は自動解除待ちの場合があります）。")
                                        : u.L(L"Opens UAC to clear AutoGuard and start EpiSensorRpc immediately without restarting Windows.", L"管理者確認（UAC）を開き、Windows を再起動せずに AutoGuard をリセットして EpiSensorRpc をすぐ開始します。"))
                       : m.Platform.SensorRpcState && *m.Platform.SensorRpcState != EpiRpcAutoBlocked && SensorRpcStoppedOrBlocked(*m.Platform.SensorRpcState)
                                     ? u.L(L"EpiSensorRpc is not running. Clears AutoGuard and starts the sensor service immediately.", L"EpiSensorRpc が停止しています。AutoGuard をリセットし、センサーサービスをすぐ開始します。")
                                     : u.L(L"Clears AutoGuard and starts EpiSensorRpc immediately without restarting Windows.", L"AutoGuard をリセットし、Windows を再起動せずに EpiSensorRpc をすぐ開始します。"));
            }
            if (guardFeedback) {
                switch (m.Guard.Result) {
                case sys::GuardActionResult::Ok:
                    g.Note(u.L(L"AutoGuard was reset and EpiSensorRpc start was requested.", L"AutoGuard をリセットし、EpiSensorRpc の開始を実行しました。"), color::Success);
                    break;
                case sys::GuardActionResult::Cancelled:
                    g.Note(u.L(L"Administrator prompt was cancelled.", L"UAC がキャンセルされました。"), color::Secondary);
                    break;
                case sys::GuardActionResult::ElevationFailed:
                    g.Note(Ui::Print(u.L(L"Could not start the elevated helper (error %lu).", L"管理者権限での実行に失敗しました（エラー %lu）。"), m.Guard.Error), color::SignalText);
                    break;
                case sys::GuardActionResult::RegistryFailed:
                    g.Note(Ui::Print(u.L(L"Could not reset AutoGuard in the registry (error %lu). Run as administrator.", L"レジストリの AutoGuard をリセットできませんでした（エラー %lu）。管理者として実行してください。"), m.Guard.Error), color::SignalText);
                    break;
                case sys::GuardActionResult::OpenFailed:
                    g.Note(Ui::Print(u.L(L"AutoGuard was reset, but EpiSensorRpc could not be opened (error %lu).", L"AutoGuard はリセットしましたが、EpiSensorRpc に接続できませんでした（エラー %lu）。"), m.Guard.Error), color::SignalText);
                    break;
                case sys::GuardActionResult::StartFailed:
                    g.Note(Ui::Print(u.L(L"AutoGuard was reset, but EpiSensorRpc refused to start (error %lu).", L"AutoGuard はリセットしましたが、EpiSensorRpc の開始に失敗しました（エラー %lu）。"), m.Guard.Error), color::SignalText);
                    break;
                default: break;
                }
            }
            if (i + 1 != r.Checks.size()) g.Divider();
        }
    }

    bool sure_ = false;
};

} // namespace app
} // namespace epi
