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
        Cellular(u);
        UfsGuard(u);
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

    static std::wstring RegStateText(sys::RegState state, bool japanese)
    {
        switch (state) {
        case sys::RegState::Home:         return japanese ? L"ホーム" : L"Home";
        case sys::RegState::Roaming:      return japanese ? L"ローミング" : L"Roaming";
        case sys::RegState::Partner:      return japanese ? L"パートナー" : L"Partner";
        case sys::RegState::Searching:    return japanese ? L"検索中" : L"Searching";
        case sys::RegState::Denied:       return japanese ? L"拒否" : L"Denied";
        case sys::RegState::Deregistered: return japanese ? L"圏外" : L"Deregistered";
        default:                          return japanese ? L"未登録" : L"None";
        }
    }

    static std::wstring SlotStateText(sys::SimSlotState state, bool japanese)
    {
        switch (state) {
        case sys::SimSlotState::Active: return japanese ? L"有効" : L"Active";
        case sys::SimSlotState::Ready:  return japanese ? L"待機中" : L"Ready";
        case sys::SimSlotState::Empty:  return japanese ? L"空" : L"Empty";
        case sys::SimSlotState::Error:  return japanese ? L"エラー" : L"Error";
        default:                        return japanese ? L"不明" : L"Unknown";
        }
    }

    static void Cellular(Ui& u)
    {
        Gui& g = u.G;
        const sys::CellularInfo& c = u.M.Cellular;
        g.Section(u.L(L"Cellular & SIM", L"モバイル通信・SIM"), 0);
        const bool registered = c.Present && (c.Registration == sys::RegState::Home || c.Registration == sys::RegState::Roaming || c.Registration == sys::RegState::Partner);
        const uint32_t dotColor = u.M.CellularSwitching ? kAmber : registered ? color::Success : c.Present ? color::Primary : color::Muted;
        const Rect head = g.Row(26, 6);
        g.Circle({head.left + 5, (head.top + head.bottom) / 2}, 4, dotColor);
        std::wstring carrier = !c.Present ? std::wstring(u.L(L"No cellular modem", L"モデムが見つかりません"))
                             : !c.ProviderName.empty() ? (c.ProviderId.empty() ? c.ProviderName : c.ProviderName + L" (" + c.ProviderId + L")")
                             : std::wstring(u.L(L"No carrier", L"キャリア未登録"));
        if (u.M.CellularSwitching) carrier = u.L(L"Switching SIM\u2026", L"SIM 切替中\u2026");
        const float badgeLeft = c.Present ? u.Badge(head.right, head.top + 2, RegStateText(c.Registration, u.Japanese), registered ? color::Success : c.Registration == sys::RegState::Denied ? color::SignalText : color::Secondary) - 8 : head.right;
        g.Fit(Rect{head.left + 18, head.top, badgeLeft, head.bottom}, carrier, 13, c.Present ? color::Primary : color::Secondary, Align::Left, true);

        u.Line(u.L(L"Data class", L"通信方式"), c.DataClass.empty() ? std::wstring(L"\u2013") : c.DataClass);
        u.Line(u.L(L"Signal", L"電波強度"), c.SignalPercent ? Ui::Print(L"%d%%", *c.SignalPercent) : std::wstring(L"\u2013"));
        const bool modemRunning = c.ModemServiceState && *c.ModemServiceState == SERVICE_RUNNING;
        u.Line(L"SpacewarModem", !c.ModemServiceState ? u.L(L"Not installed", L"未導入") : modemRunning ? u.L(L"Running", L"動作中") : u.L(L"Stopped", L"停止中"),
               modemRunning ? color::Success : !c.ModemServiceState ? color::Muted : kAmber);
        if (c.Present && c.SlotCount > 0) {
            for (int i = 0; i < std::min(c.SlotCount, 2); ++i) {
                const wchar_t* label = i == 0 ? L"SIM 1" : L"SIM 2";
                const std::wstring val = (c.CurrentSlot == i && c.SlotStates[i] == sys::SimSlotState::Active)
                    ? std::wstring(u.L(L"Active", L"有効（選択中）"))
                    : SlotStateText(c.SlotStates[i], u.Japanese) + (c.CurrentSlot == i ? std::wstring(u.L(L" (Selected)", L"（選択中）")) : std::wstring());
                u.Line(label, val, c.CurrentSlot == i ? color::Success : c.SlotStates[i] == sys::SimSlotState::Error ? color::SignalText : color::Primary);
            }
        }
        g.EndLines();

        const Rect pills = g.Row(42, 8);
        for (int i = 0; i < 2; ++i) {
            const bool on = c.Present && c.CurrentSlot == i;
            const bool enabled = c.Present && c.SlotSwitchingSupported && c.SlotCount >= 2 &&
                                 c.SlotStates[i] != sys::SimSlotState::Empty && !u.M.CellularSwitching;
            if (g.Button(Gui::Id("syssim", i), Gui::Cell(pills, i, 2, 6), i == 0 ? L"SIM 1" : L"SIM 2", on, enabled) && !on) u.Out.SwitchSim = i;
        }
        if (u.M.CellularSwitching) {
            g.Note(u.L(L"Switching SIM slot\u2026 refreshing shortly.", L"SIM スロットを切り替えています\u2026まもなく更新します。"), kAmber);
        } else if (u.M.SimSwitch.Result != sys::SimSwitchResult::None) {
            const sys::SimSwitchOutcome& o = u.M.SimSwitch;
            switch (o.Result) {
            case sys::SimSwitchResult::Ok:
                g.Note(Ui::Print(u.L(L"Switched to SIM %d.", L"SIM %d に切り替えました。"), o.TargetSlot + 1), color::Success);
                break;
            case sys::SimSwitchResult::Unsupported:
                g.Note(u.L(L"SIM slot switching is not supported by this modem.", L"このモデムは SIM 切替に対応していません。"), color::Secondary);
                break;
            case sys::SimSwitchResult::Denied:
                g.Note(Ui::Print(u.L(L"SIM switch denied (0x%08lX).", L"SIM 切替が拒否されました（0x%08lX）。"), static_cast<unsigned long>(o.Hr)), color::SignalText);
                break;
            case sys::SimSwitchResult::Busy:
                g.Note(u.L(L"Modem is busy. Try again in a moment.", L"モデムが使用中です。少し待ってから再試行してください。"), kAmber);
                break;
            default:
                g.Note(Ui::Print(u.L(L"SIM switch failed (0x%08lX, status %d).", L"SIM 切替に失敗しました（0x%08lX / 状態 %d）。"), static_cast<unsigned long>(o.Hr), o.ModemStatus), color::SignalText);
                break;
            }
        }
        if (g.Button(Gui::Id("cellularsettings"), g.Row(42), u.L(L"Open Cellular settings", L"「モバイル通信」設定を開く"))) u.Out.OpenCellular = true;
    }

    static void UfsGuard(Ui& u)
    {
        Gui& g = u.G;
        const sys::UfsInfo& f = u.M.Ufs;
        g.Section(u.L(L"UFS Storage Guard", L"UFS ストレージ保護"), 1);

        g.Label(g.Row(14, 4), u.L(L"LAYER 1 \u00B7 OS REGISTRY", L"レイヤー 1 \u00B7 OS レジストリ"), 10);
        const std::wstring ddn = !f.Known ? std::wstring(L"\u2013") : !f.DisableDeleteNotify ? std::wstring(u.L(L"Not set", L"未設定")) : *f.DisableDeleteNotify == 1 ? std::wstring(u.L(L"1 (TRIM off)", L"1（TRIM 無効）")) : Ui::Print(u.L(L"%lu (TRIM on)", L"%lu（TRIM 有効）"), *f.DisableDeleteNotify);
        u.Line(L"DisableDeleteNotify", ddn, f.DisableDeleteNotify && *f.DisableDeleteNotify == 1 ? color::Success : f.Known ? kAmber : color::Secondary);
        const std::wstring hib = !f.Known ? std::wstring(L"\u2013") : !f.HiberbootEnabled ? std::wstring(u.L(L"Not set", L"未設定")) : *f.HiberbootEnabled == 0 ? std::wstring(u.L(L"0 (off)", L"0（無効）")) : Ui::Print(u.L(L"%lu (on)", L"%lu（有効）"), *f.HiberbootEnabled);
        u.Line(L"HiberbootEnabled", hib, f.HiberbootEnabled && *f.HiberbootEnabled == 0 ? color::Success : f.Known ? kAmber : color::Secondary);
        g.EndLines();

        (void)g.Row(6, 0);
        g.Label(g.Row(14, 4), u.L(L"LAYER 2 \u00B7 KMDF EPIUFSGUARD", L"レイヤー 2 \u00B7 KMDF EPIUFSGUARD"), 10);
        const bool filterOk = f.LowerFilterPresent.value_or(false) && (!f.ServiceStart || *f.ServiceStart == 0);
        const std::wstring filterText = !f.Known ? std::wstring(L"\u2013")
                                      : !f.LowerFilterPresent ? std::wstring(u.L(L"Unreadable", L"取得不可"))
                                      : !*f.LowerFilterPresent ? std::wstring(u.L(L"Not installed", L"未導入"))
                                      : f.ServiceStart && *f.ServiceStart != 0 ? Ui::Print(u.L(L"Start=%lu", L"Start=%lu"), *f.ServiceStart)
                                                                               : std::wstring(u.L(L"LowerFilters / Boot-Start", L"LowerFilters / Boot-Start"));
        u.Line(L"EpiUfsGuard", filterText, filterOk ? color::Success : f.LowerFilterPresent && *f.LowerFilterPresent ? kAmber : color::Muted);
        if (f.LiveStatsOk) {
            u.Line(u.L(L"Protected LUNs", L"保護 LUN"), sys::UfsLunMaskText(f.ProtectedLunMask), (f.ProtectedLunMask & 0x3Eu) == 0x3Eu ? color::Success : kAmber);
            u.Line(L"modeSenseWpPatched", std::to_wstring(f.ModeSenseWpPatched));
            u.Line(L"unmapSwallowed", std::to_wstring(f.UnmapSwallowed));
            u.Line(L"writeBlocked", std::to_wstring(f.WriteBlocked), f.WriteBlocked > 0 ? kAmber : color::Primary);
        }
        g.EndLines();

        (void)g.Row(6, 0);
        g.Label(g.Row(14, 4), u.L(L"LAYER 3 \u00B7 UEFI HW WP", L"レイヤー 3 \u00B7 UEFI HW WP"), 10);
        if (f.FlagsOk) {
            const bool pwrOn = f.PowerOnWpEn && *f.PowerOnWpEn != 0;
            u.Line(L"fPowerOnWPEn", !f.PowerOnWpEn ? std::wstring(L"\u2013") : pwrOn ? L"ON" : L"OFF", pwrOn ? color::Success : color::Muted);
            const bool permSafe = f.PermanentWpEn && *f.PermanentWpEn == 0;
            u.Line(L"fPermanentWPEn", !f.PermanentWpEn ? std::wstring(L"\u2013") : permSafe ? std::wstring(u.L(L"0 (safe)", L"0（安全）")) : std::to_wstring(*f.PermanentWpEn), permSafe ? color::Success : f.PermanentWpEn ? kAmber : color::Muted);
        } else {
            u.Line(L"fPowerOnWPEn", L"\u2013", color::Muted);
            u.Line(L"fPermanentWPEn", L"\u2013", color::Muted);
        }
        g.EndLines();

        (void)g.Row(6, 0);
        g.Label(g.Row(14, 4), u.L(L"JEDEC UFS HEALTH", L"JEDEC UFS ヘルス"), 10);
        if (f.HealthOk) {
            const uint8_t eol = f.PreEolInfo.value_or(0);
            const uint32_t eolColor = eol == 0x01 ? color::Success : eol == 0x02 ? kAmber : eol == 0x03 ? color::SignalText : color::Secondary;
            u.Line(L"bPreEOLInfo", sys::UfsPreEolText(eol, u.Japanese), eolColor);
            u.Line(L"LifeTimeEstA", f.LifeTimeEstA ? sys::UfsLifeTimeText(*f.LifeTimeEstA) : std::wstring(L"\u2013"));
            u.Line(L"LifeTimeEstB", f.LifeTimeEstB ? sys::UfsLifeTimeText(*f.LifeTimeEstB) : std::wstring(L"\u2013"));
        } else {
            u.Line(L"bPreEOLInfo", L"\u2013", color::Muted);
            u.Line(L"LifeTimeEstA / B", L"\u2013", color::Muted);
        }
        g.EndLines();

        const bool needUac = !u.M.Elevated && f.LiveNeedsAdmin;
        const wchar_t* btnLabel = u.M.UfsQuerying ? u.L(L"Reading\u2026", L"取得中\u2026")
                                : needUac ? u.L(L"      Read live UFS health", L"      UFS 詳細を取得")
                                          : u.L(L"Refresh UFS status", L"UFS 状態を更新");
        const Rect btn = g.Row(42, 6);
        if (g.Button(Gui::Id("ufsrefresh"), btn, btnLabel, false, !u.M.UfsQuerying)) {
            if (needUac) u.Out.QueryUfsElevated = true;
            else u.Out.RefreshUfs = true;
        }
        if (needUac && !u.M.UfsQuerying && g.Visible(btn)) {
            const float fullW = g.TextWidth(btnLabel, 13);
            const float shieldX = std::max(btn.left + 12.0f, (btn.left + btn.right - fullW) / 2.0f);
            g.Icon(shieldX, (btn.top + btn.bottom) / 2.0f - 8.1f, ui::icon::Shield, 1.8f, color::Primary);
        }
        if (u.M.UfsQuery.Result == sys::UfsQueryResult::Cancelled) {
            g.Note(u.L(L"Administrator prompt was cancelled.", L"UAC がキャンセルされました。"), color::Secondary);
        } else if (u.M.UfsQuery.Result == sys::UfsQueryResult::Failed) {
            g.Note(Ui::Print(u.L(L"Could not read live UFS status (error %lu).", L"UFS 詳細の取得に失敗しました（エラー %lu）。"), u.M.UfsQuery.Error), color::SignalText);
        } else if (needUac) {
            g.Note(u.L(L"Opens UAC to read live EpiUfsGuard stats and UFS flash health.", L"管理者確認（UAC）を開き、EpiUfsGuard 統計と UFS 寿命情報を取得します。"));
        }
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
