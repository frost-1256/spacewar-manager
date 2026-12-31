// SPDX-License-Identifier: MIT
//
// What the diagnostics page says about each driver and each setting of Windows, and the report for the
// clipboard. Only from the model: no Windows calls, so that logic_test can show it every kind of trouble.
#pragma once
#include "ui.hxx"

namespace epi {
namespace app {

enum class Grade { Unknown, Skipped, Ok, Warn, Error };         // Unknown and Skipped do not count
struct HealthItem {
    Grade Is = Grade::Unknown;
    int Id = 0;                                 // sys::DeviceIndex or Check
    std::wstring Name, Version, Note;
    ULONG Problem = 0;                          // CM_PROB_*
};
enum class Check { TestSigning, Dwm, AutoGuard, SleepStudy, Hibernate, SlateMode, Qci2c, UfsGuard, DisableDeleteNotify, HiberbootEnabled, SocHeat, BatteryHeat, Count };

struct HealthReport {
    std::vector<HealthItem> Drivers, Checks;
    struct Sum { int Ok = 0, Warn = 0, Error = 0; int Total() const { return Ok + Warn + Error; } } Driver, System;
    int Ok() const { return Driver.Ok + System.Ok; }
    int Warn() const { return Driver.Warn + System.Warn; }
    int Error() const { return Driver.Error + System.Error; }
    int Total() const { return Driver.Total() + System.Total(); }
    Grade Worst() const { return Error() != 0 ? Grade::Error : Warn() != 0 ? Grade::Warn : Total() != 0 ? Grade::Ok : Grade::Unknown; }
};

// Not above: green, amber. In MB, and 0.1 degrees C. The upper limits of the heat are those of the driver.
inline constexpr int kDwmGood = 299, kDwmWarn = 450;
inline constexpr int kSocGood = 750, kSocWarn = 850, kBatteryGood = 400, kBatteryWarn = 450;
// EpiSensorRpc sets its guard by itself at the start and clears it after a healthy minute.
inline constexpr uint64_t kGuardSeconds = 180;

inline bool SensorRpcActive(DWORD state) { return sys::SensorRpcStateActive(state); }
inline bool SensorRpcStoppedOrBlocked(DWORD state)
{
    return state == EpiRpcAutoBlocked || state == EpiRpcStopped || state == EpiRpcNoFiles ||
           state == EpiRpcSmmuRefused || state == EpiRpcNoChannel || state == EpiRpcNoMemory ||
           state == EpiRpcGaveUp || state == EpiRpcBusy;
}
inline bool ShowSensorGuardAction(const sys::PlatformInfo& p)
{
    return p.AutoGuard.value_or(0) != 0 || (p.SensorRpcState && SensorRpcStoppedOrBlocked(*p.SensorRpcState));
}
inline bool SensorGuardRunningBootGuard(const sys::PlatformInfo& p)
{
    return p.SensorRpcState && p.AutoGuard.value_or(0) != 0 && SensorRpcActive(*p.SensorRpcState) && p.UptimeSeconds < kGuardSeconds;
}
inline bool CanResetSensorGuard(const sys::PlatformInfo& p, bool = false)
{
    return ShowSensorGuardAction(p) && !SensorGuardRunningBootGuard(p);
}

constexpr Grade GradeOf(int value, int good, int warn) { return value <= good ? Grade::Ok : value <= warn ? Grade::Warn : Grade::Error; }

// "1.0.0.7" as a number to compare. 0: no version.
inline uint64_t VersionNumber(const std::wstring& text)
{
    uint64_t out = 0, part = 0;
    int parts = 0;
    for (const wchar_t c : text + L".") {
        if (c >= L'0' && c <= L'9') part = std::min<uint64_t>(part * 10 + static_cast<uint64_t>(c - L'0'), 0xFFFF);
        else if (c == L'.' && parts < 4) { out = out << 16 | part; part = 0; ++parts; }
        else return 0;
    }
    return parts == 4 ? out : 0;
}

class Doctor {
public:
    Doctor(const Model& model, bool japanese) : m_(model), japanese_(japanese) {}

    HealthReport Run() const
    {
        HealthReport r;
        for (const int id : {sys::kDevPmic, sys::kDevPort, sys::kDevGlyph, sys::kDevHaptics, sys::kDevFlash, sys::kDevCamera, sys::kDevCameraDiag, sys::kDevSensorRpc, sys::kDevSensors, sys::kDevAudio, sys::kDevGpu,
                             sys::kDevFingerprint, sys::kDevQupI2c, sys::kDevQupI2cSpb, sys::kDevQupUart, sys::kDevQupGpi, sys::kDevQupSpi,
                             sys::kDevIpa, sys::kDevMbb, sys::kDevRmtfsMem,
                             sys::kDevTouch, sys::kDevWifi, sys::kDevBluetooth, sys::kDevAdsp}) r.Drivers.push_back(Driver(id));
        for (int i = 0; i < static_cast<int>(Check::Count); ++i) r.Checks.push_back(System(static_cast<Check>(i)));
        const auto count = [](const std::vector<HealthItem>& items, HealthReport::Sum* sum) {
            for (const HealthItem& i : items) { sum->Ok += i.Is == Grade::Ok; sum->Warn += i.Is == Grade::Warn; sum->Error += i.Is == Grade::Error; }
        };
        count(r.Drivers, &r.Driver);
        count(r.Checks, &r.System);
        return r;
    }
    static bool Core(int id) { return id >= sys::kDevTouch; }
    // What the codes of the Device Manager mean.
    std::wstring ProblemText(ULONG code) const
    {
        switch (code) {
        case 0: return L(L"not started", L"開始していません");
        case CM_PROB_FAILED_START: return L(L"cannot start", L"開始できません");
        case CM_PROB_NEED_RESTART: return L(L"needs a restart", L"再起動が必要です");
        case CM_PROB_DISABLED: return L(L"disabled", L"無効になっています");
        case CM_PROB_FAILED_INSTALL: return L(L"no driver installed", L"ドライバーが入っていません");
        case CM_PROB_FAILED_ADD: return L(L"Windows could not load the driver", L"ドライバーを読み込めません");
        case CM_PROB_FAILED_DRIVER_ENTRY: return L(L"the driver refused to start", L"ドライバーが初期化に失敗しました");
        case CM_PROB_DRIVER_FAILED_LOAD: return L(L"the driver file is damaged or missing", L"ドライバーが壊れているか、ありません");
        case CM_PROB_FAILED_POST_START: return L(L"stopped after an error", L"エラーのため停止しました");
        case CM_PROB_UNSIGNED_DRIVER: return L(L"signature not accepted", L"署名を確認できません");
        default: return L(L"see Device Manager", L"デバイスマネージャーを確認してください");
        }
    }

private:
    const wchar_t* L(const wchar_t* english, const wchar_t* japanese) const { return japanese_ ? japanese : english; }

    HealthItem Driver(int id) const
    {
        const sys::DeviceInfo& d = m_.Devices.Devices[id];
        HealthItem h;
        h.Id = id;
        h.Name = sys::kIds[id].Name;
        h.Version = d.Version;
        if (!m_.Scanned) { h.Note = L(L"checking\u2026", L"確認中\u2026"); return h; }
        const bool optional = id == sys::kDevCameraDiag ||
                              id == sys::kDevFingerprint ||
                              id == sys::kDevQupI2c || id == sys::kDevQupI2cSpb ||
                              id == sys::kDevQupUart || id == sys::kDevQupGpi || id == sys::kDevQupSpi ||
                              id == sys::kDevIpa || id == sys::kDevMbb || id == sys::kDevRmtfsMem;
        if (d.State == sys::Health::Absent) {
            h.Is = optional ? Grade::Skipped : Core(id) ? Grade::Error : Grade::Warn;
            h.Note = id == sys::kDevCameraDiag ? L(L"not needed, only for tests", L"任意（テスト用のドライバー）")
                   : optional ? L(L"not installed (optional)", L"未導入（任意）")
                   : Core(id) ? L(L"Windows does not find the hardware", L"ハードウェアが見つかりません")
                              : L(L"not installed", L"インストールされていません");
            return h;
        }
        if (d.State == sys::Health::Disabled) {
            h.Is = optional ? Grade::Skipped : Grade::Warn;
            h.Problem = d.Problem;
            h.Note = ProblemText(d.Problem);
            return h;
        }
        if (d.State == sys::Health::Fault) {
            h.Is = Grade::Error;
            h.Problem = d.Problem;
            h.Note = Ui::Print(L(L"Code %lu: ", L"コード %lu: "), d.Problem) + ProblemText(d.Problem);
            return h;
        }
        h.Is = Grade::Ok;
        h.Note = L(L"running", L"動作中");
        Live(id, d, &h);
        return h;
    }
    static void Set(HealthItem* h, Grade grade, const std::wstring& note) { h->Is = std::max(h->Is, grade); h->Note = note; }

    // What the driver itself says, if it can be asked.
    void Live(int id, const sys::DeviceInfo& d, HealthItem* h) const
    {
        const std::wstring closed = L(L"runs, but does not answer this app", L"動作中ですが、アプリから接続できません");
        switch (id) {
        case sys::kDevPort: {
            const uint64_t version = VersionNumber(d.Version);
            const EPIPORT_STATUS& s = m_.Port.Status;
            if ((version != 0 && version < VersionNumber(L"1.0.0.7")) || (!m_.Port.Connected && m_.Port.OldDriver)) return Set(h, Grade::Warn, L(L"too old, 1.0.0.7 is needed", L"古いバージョンです（1.0.0.7 が必要）"));
            if (!m_.Port.Connected) return Set(h, Grade::Error, closed);
            return Set(h, s.FailedRequests ? Grade::Warn : Grade::Ok, Ui::Print(L(L"%lu requests, %lu errors", L"リクエスト %lu・エラー %lu"), s.ReadRequests + s.WriteRequests, s.FailedRequests));
        }
        case sys::kDevPmic:
            // The same hardware ID belongs to the driver of Qualcomm, which works, too.
            if (!d.Service.empty() && CompareStringOrdinal(d.Service.c_str(), -1, L"EpiPmicGlink", -1, TRUE) != CSTR_EQUAL) {
                h->Is = Grade::Skipped;
                h->Note = L(L"optional, qcpmicglink is in use", L"任意（qcpmicglink を使用中）");
                return;
            }
            if (m_.Port.Connected) h->Note = (m_.Port.Status.Flags & EPIPORT_FLAG_EPIPMIC) != 0 ? L(L"linked with EpiPort", L"EpiPort と接続済み") : L(L"not linked with EpiPort", L"EpiPort と未接続");
            return;
        case sys::kDevGlyph: {
            const led::Snapshot& g = m_.Glyph;
            if (!g.Connected) return Set(h, Grade::Error, closed);
            if (!g.Status.Ready || g.LastResult == led::DevResult::Hardware) return Set(h, Grade::Error, L(L"the LED chip does not answer", L"LED チップが応答しません"));
            if (g.Diagnostics && g.Diagnostics->PinsLost) return Set(h, Grade::Error, L(L"another driver has taken the pins", L"別のドライバーがピンを使用しています"));
            const uint32_t errors = GlyphErrors(g);
            return Set(h, errors ? Grade::Warn : Grade::Ok, Ui::Print(L(L"I2C errors %u, GCCR %d", L"I2C エラー %u・GCCR %d"), errors, g.LiveCurrents ? g.Currents.Current : g.Status.Current));
        }
        case sys::kDevHaptics: {
            const motor::Snapshot& n = m_.Haptics;
            if (!n.Connected) return Set(h, Grade::Error, m_.HapticsRefused ? L(L"too old, 1.0.0.3 is needed", L"古いバージョンです（1.0.0.3 が必要）") : closed);
            if ((n.Status.Blocked & ~EPIHAP_BLOCK_NOT_PROBED) != 0) return Set(h, Grade::Error, Ui::Print(L"BLOCKED 0x%04X", n.Status.Blocked));
            return Set(h, n.Status.BusErrors || n.Status.WatchdogStops ? Grade::Warn : Grade::Ok, Ui::Print(L(L"heat %u%%, SPMI errors %u, played %u", L"発熱 %u%%・SPMI エラー %u・再生 %u"), n.Heat, n.Status.BusErrors, n.Status.Plays));
        }
        case sys::kDevFlash: {
            const EPIFLASH_STATUS& s = m_.Flash.Status;
            if (!m_.Flash.Connected) return Set(h, Grade::Error, closed);
            if ((boost::LightTrouble(s) & ~EPIFLASH_BLOCK_NOT_PROBED) != 0) return Set(h, Grade::Error, Ui::Print(L"BLOCKED 0x%04lX", s.Blocked));
            const std::wstring light = s.Mode == EPIFLASH_MODE_TORCH ? Ui::Print(L(L"light on, %lu mA", L"点灯中 %lu mA"), s.CurrentMa) : std::wstring(L(L"light off", L"消灯中"));
            if (s.LastFault != 0 || s.FaultStops != 0 || s.BusErrors != 0) return Set(h, Grade::Warn, light + L(L", ", L"・") + FlashFault(s));
            if (s.Mode == EPIFLASH_MODE_OFF && m_.Port.Connected && boost::ShareOn(m_.Port.Status)) return Set(h, Grade::Ok, L(L"locked while Battery Share is on (boost protection)", L"バッテリーシェア中のためロック（昇圧保護）"));
            return Set(h, Grade::Ok, light + L(L", no faults", L"・異常なし"));
        }
        case sys::kDevCamera: {
            const int active = static_cast<int>(std::count(std::begin(m_.Devices.Lenses), std::end(m_.Devices.Lenses), sys::Health::Online));
            return Set(h, active == sys::kLenses ? Grade::Ok : Grade::Warn, Ui::Print(L(L"%d of %d cameras ready", L"カメラ %d / %d 台が使用可能"), active, sys::kLenses));
        }
        case sys::kDevCameraDiag:
            if (m_.Devices.CameraConflict()) return Set(h, Grade::Error, L(L"collides with EpiCamAvs, disable one", L"EpiCamAvs と競合します。片方を無効にしてください"));
            return Set(h, Grade::Warn, L(L"test driver is on, no cameras in Windows", L"テスト用が有効です（カメラアプリは使えません）"));
        case sys::kDevSensorRpc:
            if (m_.Platform.SensorRpcState) {
                const DWORD st = *m_.Platform.SensorRpcState;
                const bool guard = m_.Platform.AutoGuard.value_or(0) != 0;
                if (st == EpiRpcAutoBlocked) return Set(h, Grade::Warn, L(L"AutoGuard: automatic start is skipped", L"AutoGuard: 自動起動スキップ中"));
                if (SensorRpcStoppedOrBlocked(st)) return Set(h, Grade::Warn, SensorRpcStateText(st));
                if (SensorRpcActive(st)) {
                    if (guard) return Set(h, Grade::Warn, SensorRpcStateText(st) + (m_.Platform.UptimeSeconds < kGuardSeconds ? L(L" (AutoGuard active during startup)", L"（起動時 AutoGuard 監視中）") : L(L" (AutoGuard still set)", L"（AutoGuard が残っています）")));
                    return Set(h, st == EpiRpcRetrying ? Grade::Warn : Grade::Ok, SensorRpcStateText(st));
                }
                return Set(h, guard ? Grade::Warn : Grade::Ok, guard ? SensorRpcStateText(st) + L(L" (AutoGuard is set)", L"（AutoGuard セット中）") : SensorRpcStateText(st));
            }
            if (m_.Platform.AutoGuard.value_or(0) != 0) return Set(h, Grade::Warn, GuardText());
            return;
        case sys::kDevFingerprint: {
            const uint64_t version = VersionNumber(d.Version);
            if (version != 0 && version < VersionNumber(L"1.0.0.3"))
                return Set(h, Grade::Warn, L(L"too old, 1.0.0.3 is needed", L"古いバージョンです（1.0.0.3 が必要）"));
            if (!m_.Platform.Known) return;
            if (m_.Platform.FpEngineAdapter && !*m_.Platform.FpEngineAdapter)
                return Set(h, Grade::Error, L(L"SpacewarEngineAdapter.dll missing", L"SpacewarEngineAdapter.dll が見つかりません"));
            if (!m_.Platform.WbioSrvcState || *m_.Platform.WbioSrvcState != SERVICE_RUNNING)
                return Set(h, Grade::Warn, L(L"WbioSrvc is not running", L"WbioSrvc が停止しています"));
            if (!m_.Platform.FodOverlayState || *m_.Platform.FodOverlayState != SERVICE_RUNNING)
                return Set(h, Grade::Warn, L(L"FOD overlay service is not running", L"FOD オーバーレイが停止しています"));
            if (m_.Platform.QcTreeFsListener && *m_.Platform.QcTreeFsListener != 0)
                return Set(h, Grade::Warn, L(L"QcTrEE FSListener should be 0", L"QcTrEE FSListener は 0 が推奨です"));
            return Set(h, Grade::Ok, L(L"Windows Hello & FOD overlay running", L"Windows Hello・FOD オーバーレイ動作中"));
        }
        default: return;
        }
    }
    std::wstring SensorRpcStateText(DWORD state) const
    {
        switch (state) {
        case EpiRpcIdle: return L(L"idle", L"待機中");
        case EpiRpcWaitingFiles: return L(L"waiting for sensor files", L"センサーファイル待機中");
        case EpiRpcWaitingChannel: return L(L"waiting for ADSP channel", L"ADSP チャネル待機中");
        case EpiRpcAttaching: return L(L"attaching to ADSP", L"ADSP に接続中");
        case EpiRpcListening: return L(L"listening", L"接続済み");
        case EpiRpcRetrying: return L(L"retrying ADSP connection", L"ADSP 再接続中");
        case EpiRpcStopped: return L(L"stopped", L"停止中");
        case EpiRpcNoFiles: return L(L"sensor files missing", L"センサーファイルがありません");
        case EpiRpcSmmuRefused: return L(L"SMMU check refused", L"SMMU チェックで拒否");
        case EpiRpcNoChannel: return L(L"ADSP channel unavailable", L"ADSP チャネル未接続");
        case EpiRpcNoMemory: return L(L"out of memory", L"メモリ不足");
        case EpiRpcGaveUp: return L(L"gave up after ADSP refusals", L"ADSP 拒否により停止");
        case EpiRpcBusy: return L(L"ADSP busy (restart needed)", L"ADSP ビジー（再起動が必要）");
        case EpiRpcAutoBlocked: return L(L"automatic start is skipped (AutoBlocked)", L"自動起動スキップ中（AutoBlocked）");
        default: return Ui::Print(L(L"state %lu", L"状態 %lu"), state);
        }
    }
    std::wstring GuardText() const
    {
        return m_.Platform.UptimeSeconds < kGuardSeconds ? L(L"AutoGuard is set: normal in the first minutes", L"AutoGuard セット中（起動直後は正常）") : L(L"AutoGuard: automatic start is skipped", L"AutoGuard: 自動起動スキップ中");
    }

public:
    static uint32_t GlyphErrors(const led::Snapshot& g)
    {
        return g.Status.Failures + (g.Diagnostics ? g.Diagnostics->PinMismatches + g.Diagnostics->ArbitrationLosses + g.Diagnostics->Timeouts : 0);
    }
    std::wstring FlashFault(const EPIFLASH_STATUS& s) const
    {
        const ULONG f = s.LastFault;            // STATUS1 | STATUS2 << 8 | STATUS3 << 16 | INT_RT_STS << 24
        if ((f & 0x7000) != 0) return L(L"was too hot", L"過熱を検出");
        if ((f & 0x0F00) != 0) return L(L"supply was too weak", L"電源不足を検出");
        if ((f & 0x00FF) != 0) return L(L"LED circuit fault", L"LED 回路の異常");
        if (f != 0) return Ui::Print(L(L"fault 0x%08lX", L"異常 0x%08lX"), f);
        return s.BusErrors != 0 ? Ui::Print(L(L"SPMI errors %lu", L"SPMI エラー %lu"), s.BusErrors) : Ui::Print(L(L"fault stops %lu", L"異常停止 %lu"), s.FaultStops);
    }

private:
    HealthItem System(Check check) const
    {
        const sys::PlatformInfo& p = m_.Platform;
        HealthItem h;
        h.Id = static_cast<int>(check);
        const auto name = [&](const wchar_t* text) { h.Name = text; };
        // wanted: the good value. missing: what it means if there is none.
        const auto value = [&](const std::optional<DWORD>& v, DWORD wanted, Grade bad, Grade missing, const wchar_t* why) {
            h.Is = !p.Known ? Grade::Unknown : !v ? missing : *v == wanted ? Grade::Ok : bad;
            h.Note = !p.Known ? L(L"checking\u2026", L"確認中\u2026") : v ? std::to_wstring(*v) : std::wstring(L(L"not set", L"未設定"));
            if (h.Is > Grade::Ok) h.Note += Ui::Print(L(L" (should be %lu): ", L"（推奨 %lu）: "), wanted) + why;
        };
        const auto heat = [&](int16_t deciC, int good, int warn) {
            if (deciC == port::kNoTemperature) { h.Is = Grade::Skipped; h.Note = L(L"needs EpiPort", L"EpiPort が必要です"); return; }
            h.Is = GradeOf(deciC, good, warn);
            h.Note = Ui::Degrees(deciC) + (h.Is == Grade::Ok ? L"" : h.Is == Grade::Warn ? L(L", warm", L"（高め）") : L(L", too hot", L"（高温）"));
        };
        switch (check) {
        case Check::TestSigning:
            name(L(L"Test signing", L"テスト署名モード"));
            if (!p.Known) h.Note = L(L"checking\u2026", L"確認中\u2026");
            else if (!p.TestSigning) { h.Is = Grade::Warn; h.Note = L(L"could not be read", L"読み取れませんでした"); }
            else { h.Is = *p.TestSigning ? Grade::Ok : Grade::Error; h.Note = *p.TestSigning ? L(L"on", L"オン") : L(L"off: these drivers will not load", L"オフ: ドライバーを読み込めません"); }
            break;
        case Check::Dwm:
            name(L(L"Desktop (dwm.exe) memory", L"デスクトップ（dwm.exe）のメモリ"));
            if (!p.Known) h.Note = L(L"checking\u2026", L"確認中\u2026");
            else if (p.DwmMb < 0) { h.Is = Grade::Skipped; h.Note = L(L"could not be read", L"読み取れませんでした"); }
            else { h.Is = GradeOf(p.DwmMb, kDwmGood, kDwmWarn); h.Note = Ui::Print(L"%d MB", p.DwmMb) + (h.Is == Grade::Ok ? L"" : h.Is == Grade::Warn ? L(L", more than usual", L"（多め）") : L(L", a restart helps", L"（再起動をおすすめします）")); }
            break;
        case Check::AutoGuard:
            name(L"EpiSensorRpc AutoGuard");
            if (!p.Known) h.Note = L(L"checking\u2026", L"確認中\u2026");
            else if (p.SensorRpcState) {
                const DWORD st = *p.SensorRpcState;
                const std::wstring prefix = p.AutoGuard ? std::to_wstring(*p.AutoGuard) + L": " : L"";
                if (st == EpiRpcAutoBlocked) {
                    h.Is = Grade::Warn;
                    h.Note = prefix + L(L"automatic start is skipped (AutoBlocked)", L"自動起動スキップ中（AutoBlocked）");
                } else if (SensorRpcStoppedOrBlocked(st)) {
                    h.Is = Grade::Warn;
                    h.Note = prefix + SensorRpcStateText(st);
                } else if (p.AutoGuard.value_or(0) != 0) {
                    h.Is = Grade::Warn;
                    if (SensorRpcActive(st))
                        h.Note = std::to_wstring(*p.AutoGuard) + (p.UptimeSeconds < kGuardSeconds ? L(L": startup guard active while running (", L": 起動時ガード監視中（") : L(L": still set while running (", L": 稼働中ですが解除されていません（")) + SensorRpcStateText(st) + L(L")", L"）");
                    else
                        h.Note = std::to_wstring(*p.AutoGuard) + L": " + SensorRpcStateText(st);
                } else if (!p.AutoGuard) {
                    h.Is = Grade::Skipped;
                    h.Note = L(L"not set", L"未設定");
                } else {
                    h.Is = Grade::Ok;
                    h.Note = L"0" + std::wstring(L(L" (", L"（")) + SensorRpcStateText(st) + L(L")", L"）");
                }
            }
            else if (!p.AutoGuard) { h.Is = Grade::Skipped; h.Note = L(L"not set", L"未設定"); }
            else { h.Is = *p.AutoGuard == 0 ? Grade::Ok : Grade::Warn; h.Note = *p.AutoGuard == 0 ? std::wstring(L"0") : std::to_wstring(*p.AutoGuard) + (p.UptimeSeconds < kGuardSeconds ? L(L": normal in the first minutes", L": 起動直後は正常です") : L(L": automatic start is skipped", L": 自動起動スキップ中")); }
            break;
        // The next four judge like spacewar-doctor.ps1 (qci2c may also be absent when replaced by OSS QUP).
        case Check::SleepStudy: name(L"SleepStudyDisabled"); value(p.SleepStudyDisabled, 1, Grade::Error, Grade::Error, L(L"risk of a crash in sleep", L"スリープ中に落ちるおそれ")); break;
        case Check::Hibernate: name(L"HibernateEnabled"); value(p.HibernateEnabled, 0, Grade::Warn, Grade::Warn, L(L"risk of a crash with an empty battery", L"電池切れ時に落ちるおそれ")); break;
        case Check::SlateMode: name(L"ConvertibleSlateMode"); value(p.SlateMode, 0, Grade::Warn, Grade::Warn, L(L"rotation may not work", L"自動回転が働かないおそれ")); break;
        case Check::Qci2c:
            name(L(L"qci2c start type", L"qci2c の起動設定"));
            if (!p.Known) h.Note = L(L"checking\u2026", L"確認中\u2026");
            else if (!p.Qci2cStart) { h.Is = Grade::Ok; h.Note = L(L"absent (OSS QUP)", L"未導入 / 削除済み（OSS QUP）"); }
            else value(p.Qci2cStart, 4, Grade::Error, Grade::Ok, L(L"risk of a crash", L"突然落ちるおそれ"));
            break;
        case Check::UfsGuard: {
            name(L"EpiUfsGuard");
            const sys::UfsInfo& u = m_.Ufs;
            if (!u.Known) { h.Note = L(L"checking\u2026", L"確認中\u2026"); break; }
            Grade g = Grade::Ok;
            std::wstring note;
            if (!u.LowerFilterPresent) {
                g = Grade::Warn;
                note = L(L"LowerFilters unreadable", L"LowerFilters を読み取れません");
            } else if (!*u.LowerFilterPresent) {
                g = Grade::Warn;
                note = L(L"not installed", L"未導入");
            } else if (u.ServiceStart && *u.ServiceStart != 0) {
                g = Grade::Warn;
                note = Ui::Print(L(L"not Boot-Start (Start=%lu)", L"Boot-Start ではありません（Start=%lu）"), *u.ServiceStart);
            } else if (u.LiveStatsOk) {
                note = std::wstring(L(L"Boot-Start, ", L"Boot-Start・")) + sys::UfsLunMaskText(u.ProtectedLunMask);
                if (u.ActiveFilterCount == 0 || u.UfsDisksSeen == 0 || u.UfsUnresolvedSeen > 0 || (u.ProtectedLunMask & 0x3Eu) != 0x3Eu) {
                    g = Grade::Warn;
                }
            } else {
                note = u.LiveNeedsAdmin ? L(L"Boot-Start (live stats need admin)", L"Boot-Start（詳細取得は管理者権限が必要）") : L"Boot-Start";
            }
            if (u.FlagsOk) {
                if (u.PowerOnWpEn) {
                    note += *u.PowerOnWpEn != 0 ? L(L", HW WP ON", L"・HW WP ON") : L(L", HW WP OFF", L"・HW WP OFF");
                    if (*u.PowerOnWpEn == 0) g = std::max(g, Grade::Warn);
                }
                if (u.PermanentWpEn && *u.PermanentWpEn != 0) {
                    note += L(L", PermWP=1", L"・PermWP=1");
                    g = std::max(g, Grade::Warn);
                }
            }
            if (u.HealthOk && u.PreEolInfo) {
                const uint8_t eol = *u.PreEolInfo;
                if (eol == 0x01) note += L(L", EOL Normal", L"・寿命 正常");
                else if (eol == 0x02) { note += L(L", EOL Warning", L"・寿命 注意"); g = std::max(g, Grade::Warn); }
                else if (eol == 0x03) { note += L(L", EOL Critical", L"・寿命 危険"); g = std::max(g, Grade::Error); }
                else note += L(L", EOL Unknown", L"・寿命 不明");
            }
            h.Is = g;
            h.Note = note;
            break;
        }
        case Check::DisableDeleteNotify: {
            name(L"DisableDeleteNotify");
            const sys::UfsInfo& u = m_.Ufs;
            h.Is = !u.Known ? Grade::Unknown : !u.DisableDeleteNotify ? Grade::Warn : *u.DisableDeleteNotify == 1 ? Grade::Ok : Grade::Warn;
            h.Note = !u.Known ? L(L"checking\u2026", L"確認中\u2026") : u.DisableDeleteNotify ? std::to_wstring(*u.DisableDeleteNotify) : std::wstring(L(L"not set", L"未設定"));
            if (h.Is > Grade::Ok) h.Note += L(L" (should be 1): keep TRIM/UNMAP off for UFS safety", L"（推奨 1）: UFS 保護のため TRIM/UNMAP 無効を推奨");
            break;
        }
        case Check::HiberbootEnabled: {
            name(L"HiberbootEnabled");
            const sys::UfsInfo& u = m_.Ufs;
            h.Is = !u.Known ? Grade::Unknown : !u.HiberbootEnabled ? Grade::Warn : *u.HiberbootEnabled == 0 ? Grade::Ok : Grade::Warn;
            h.Note = !u.Known ? L(L"checking\u2026", L"確認中\u2026") : u.HiberbootEnabled ? std::to_wstring(*u.HiberbootEnabled) : std::wstring(L(L"not set", L"未設定"));
            if (h.Is > Grade::Ok) h.Note += L(L" (should be 0): disable Fast Startup for dual-boot safety", L"（推奨 0）: デュアルブート保護のため高速スタートアップ無効を推奨");
            break;
        }
        case Check::SocHeat: name(L(L"SoC peak temperature", L"SoC の最高温度")); heat(SocPeak(m_), kSocGood, kSocWarn); break;
        default:
            name(L(L"Battery temperature", L"電池の温度"));
            heat(m_.Port.Connected && (m_.Port.Status.Valid & EPIPORT_VALID_TEMP) != 0 ? static_cast<int16_t>(m_.Port.Status.TempDeciC) : port::kNoTemperature, kBatteryGood, kBatteryWarn);
            break;
        }
        return h;
    }

    const Model& m_;
    bool japanese_;
};

inline const wchar_t* GradeName(Grade g) { return g == Grade::Ok ? L"OK" : g == Grade::Warn ? L"WARN" : g == Grade::Error ? L"ERR" : L"--"; }

// Markdown. Only what is on the page: no user, computer or network name, no paths, no instance IDs.
inline std::wstring ReportText(const Model& m, bool japanese)
{
    const HealthReport r = Doctor(m, japanese).Run();
    const auto L = [&](const wchar_t* english, const wchar_t* japaneseText) { return japanese ? japaneseText : english; };
    std::wstring out = std::wstring(L"# Spacewar Manager ") + kVersion + L(L" health report", L" 診断レポート") + L"\r\n\r\n";
    const time_t t = static_cast<time_t>(m.Platform.At);
    tm local = {};
    if (m.Platform.Known && localtime_s(&local, &t) == 0) out += Ui::Print(L"- %ls: %04d-%02d-%02d %02d:%02d\r\n", L(L"Checked", L"診断日時"), local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min);
    if (!m.Platform.Windows.empty()) out += L"- Windows: " + m.Platform.Windows + L"\r\n";
    out += Ui::Print(L"- %ls: %d / %d OK, %d WARN, %d ERR\r\n", L(L"Result", L"結果"), r.Ok(), r.Total(), r.Warn(), r.Error());
    const auto table = [&](const wchar_t* title, const std::vector<HealthItem>& items, bool versions) {
        out += std::wstring(L"\r\n## ") + title + L"\r\n\r\n";
        for (const HealthItem& i : items) out += Ui::Print(L"- [%ls] ", GradeName(i.Is)) + i.Name + (versions && !i.Version.empty() ? L" " + i.Version : L"") + L": " + i.Note + L"\r\n";
    };
    table(L(L"Drivers", L"ドライバー"), r.Drivers, true);
    table(L(L"System", L"システム"), r.Checks, false);
    return out;
}

} // namespace app
} // namespace epi
