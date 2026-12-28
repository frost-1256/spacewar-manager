// SPDX-License-Identifier: MIT
//
// The vibration motor: touch, typing, music, and a tester. The same functions as EpiHaptics Studio.
#pragma once
#include "ui.hxx"

namespace epi {
namespace app {

class HapticsPage {
public:
    void Run(Ui& u)
    {
        u_ = &u;
        g_ = &u.G;
        s_ = &u.S.Haptics;
        n_ = &u.M.Haptics;
        if (n_->Hits != hits_) { hits_ = n_->Hits; rippleAt_ = u.Now; }
        Motor();
        Music();
        Touch();
        Typing();
        Pads();
        Driver();
    }
    bool Moving(double now) const { return now - rippleAt_ < kRippleSeconds; }

private:
    using DevResult = motor::DevResult;
    using Hit = motor::Hit;
    static constexpr double kRippleSeconds = 0.45;
    const wchar_t* L(const wchar_t* english, const wchar_t* japanese) const { return u_->L(english, japanese); }
    void Strength(const char* id, int* value) { (void)u_->Slide(id, 0, L(L"Strength", L"強さ"), value, 1, 100, Ui::Unit(L"%", 5)); }
    void Styles(const char* id, motor::Style* style)
    {
        const wchar_t* const names[] = {L"TICK", L"CLICK", L"THUD"};
        (void)u_->Choice(id, names, style);
    }

    void Motor()
    {
        Gui& g = *g_;
        g.Section(L(L"Motor", L"モーター"), 0);
        const bool blocked = n_->Connected && (n_->LastResult == DevResult::Denied || (n_->Status.Blocked & ~EPIHAP_BLOCK_NOT_PROBED) != 0);
        const bool failed = n_->Connected && n_->LastResult == DevResult::Failed;
        if (!n_->Connected)
            u_->NotConnected(u_->M.HapticsRefused ? L(L"This driver only lets administrators in. EpiHaptics 1.0.0.3 or later is needed.", L"このドライバーは管理者しか使えません。EpiHaptics 1.0.0.3 以降が必要です。")
                                                  : L(L"Install the EpiHaptics driver to feel something. The settings below are kept.", L"EpiHaptics ドライバーを入れると振動します。下の設定は保存されます。"));
        const Rect r = g.Row(150, 8);
        const auto readout = [&](float y, const wchar_t* label, const std::wstring& value) {
            g.Label(ui::MakeRect(r.left, y, 100, 14), label, 10);
            g.Dots(r.left, y + 17, value, 2.3f);
        };
        readout(r.top, L(L"HITS", L"回数"), std::to_wstring(n_->Hits));
        readout(r.top + 50, L(L"HEAT %", L"発熱 %"), std::to_wstring(std::min(n_->Heat, 999u)));
        const bool eased = n_->Heat > 55;       // from here on the player takes lighter hits for the music
        g.Fit(ui::MakeRect(r.left, r.top + 104, r.right - r.left - 160, 40),
              !n_->Connected ? L"" : blocked ? L"BLOCKED" : failed ? L(L"Error, trying again", L"エラー（再試行中）") : !s_->Enabled ? L(L"Paused", L"一時停止中") : eased ? L(L"Warm: lighter hits", L"高温のため軽く振動中") : L(L"Ready", L"使用できます"),
              12, blocked || failed ? color::SignalText : eased ? kAmber : s_->Enabled ? color::Success : color::Secondary);
        Field(Rect{r.right - 150, r.top, r.right, r.bottom});

        // Works also while the rest is paused.
        const Rect test = g.Row(56, 8);
        const Gui::Press p = g.Area(Gui::Id("testpulse"), test);
        if (g.Visible(test)) {
            g.Fill(test, n_->Connected ? color::Display : color::Raised, ui::kRadiusControl, p.Hover || p.Held ? 0.8f : 1.0f);
            const float width = g.TextWidth(L(L"Test pulse", L"テスト振動"), 16, true);
            const float x = (test.left + test.right - width - 26) / 2;
            g.Icon(x, (test.top + test.bottom) / 2 - 8.1f, ui::icon::Vibrate, 1.8f, n_->Connected ? color::Bg : color::Muted);
            g.Text(Rect{x + 26, test.top, x + 30 + width, test.bottom}, L(L"Test pulse", L"テスト振動"), 16, n_->Connected ? color::Bg : color::Muted, Align::Left, true);
        }
        if (p.Clicked && n_->Connected) Play(Hit::Kind::Effect, EPIHAP_EFFECT_CLICK);
        g.Note(L(L"One short click at 170 Hz, the resonance of the motor.", L"モーターの共振点 170 Hz の短いクリックを 1 回鳴らします。"));
        (void)u_->Check("master", L(L"Haptics in the background", L"バックグラウンドの振動"), &s_->Enabled);
        if (!s_->Enabled) g.Note(L(L"Paused: touch, typing and music do not vibrate.", L"一時停止中: タッチ・入力・音楽では振動しません。"));
        if (u_->M.InputFailed) g.Note(L(L"Windows did not allow listening to input.", L"入力を監視できませんでした。"), color::SignalText);
    }
    // A round field of dots. A hit runs through it from the middle.
    void Field(const Rect& r)
    {
        Gui& g = *g_;
        if (!g.Target || !g.Visible(r)) return;
        const Point c{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        const float pitch = (r.right - r.left) / 2 / 9.6f;
        const float age = static_cast<float>(std::clamp((u_->Now - rippleAt_) / kRippleSeconds, 0.0, 1.0));
        const float power = Moving(u_->Now) ? (0.4f + 0.6f * static_cast<float>(n_->LastStrength) / 100) * (1 - age) : 0;
        for (int row = -9; row <= 9; ++row) for (int column = -9; column <= 9; ++column) {
            const float d = std::sqrt(static_cast<float>(row * row + column * column));
            if (d > 9.3f) continue;
            const float wave = std::exp(-0.35f * (d - 10 * age) * (d - 10 * age)) * power;
            g.Circle({c.x + static_cast<float>(column) * pitch, c.y + static_cast<float>(row) * pitch}, pitch * (0.14f + 0.28f * wave), d < 0.5f && power > 0 ? color::Signal : color::Display, std::min(1.0f, 0.22f + wave));
        }
    }

    void Music()
    {
        Gui& g = *g_;
        auto& m = s_->Music;
        g.Section(L(L"Music kick sync", L"音楽キックシンク"), 1);
        (void)u_->Check("music", L(L"Vibrate to the music", L"音楽に合わせて振動"), &m.On);
        const wchar_t* const names[] = {L"KICK PUNCH", L"BASS PULSE", L"BEAT + SNAP"};
        (void)u_->Choice("mode", names, &m.Mode);
        const wchar_t* const notes[] = {L(L"One crisp punch for every kick drum.", L"キック 1 発ごとに、キレのある一撃。"), L(L"Deep hits, and a pulse while the bass goes on.", L"重い一撃に加えて、ベースが続く間は脈打ちます。"),
                                        L(L"Kicks, with light ticks for snares and hi-hats.", L"キックに加えて、スネアやハイハットで軽いティック。")};
        g.Note(notes[static_cast<size_t>(m.Mode)]);
        Strength("musicstrength", &m.Strength);
        (void)u_->Slide("punch", 0, L(L"Sensitivity", L"感度"), &m.Punch, 0, 100, Ui::Unit(L"%", 5));
        (void)u_->Slide("maxrate", 0, L(L"Most hits a second", L"最大ヒット数"), &m.MaxRate, 8, 30, Ui::Unit(L"/s"));

        const motor::AudioFeatures& a = u_->M.Drums;
        const Rect meter = g.Row(84);
        g.Fill(meter, color::Bg, ui::kRadiusControl);
        g.Frame(meter, color::Line2, ui::kRadiusControl);
        const float bars[6] = {a.Kick, a.Snare, a.Hat, a.Low, a.Mid, a.Level};
        const wchar_t* const labels[6] = {L"KICK", L"SNARE", L"HAT", L"BASS", L"MID", L"LEVEL"};
        for (int i = 0; i < 6; ++i) {
            const Rect cell = Gui::Cell(ui::Inset(meter, 8), i, 6, 6);
            const float height = (cell.bottom - cell.top - 16) * bars[i];
            g.Fill(Rect{cell.left, cell.bottom - 16 - std::max(1.5f, height), cell.right, cell.bottom - 16}, i < 3 ? color::Display : color::Secondary);
            g.Mono(Rect{cell.left - 3, cell.bottom - 14, cell.right + 3, cell.bottom}, labels[i], 10, color::Secondary, Align::Center);
        }
        if (a.Beat > 0.3f) g.Circle({meter.right - 10, meter.top + 10}, 3.5f, color::Signal);
        g.Note(m.On && s_->Enabled ? u_->M.AudioText : std::wstring(L(L"Off", L"オフ")));
        g.Note(L(L"Listens to what the speaker plays, at any volume. If a fast passage makes the motor warm, the hits get lighter instead of stopping.",
                 L"スピーカーの再生音を聞き取ります（音量は問いません）。速い連打でモーターが温まると、止めずに軽い振動へ切り替えます。"));
    }
    void Touch()
    {
        Gui& g = *g_;
        g.Section(L(L"Touch", L"タッチ"), 0);
        (void)u_->Check("touch", L(L"Vibrate when a finger touches the screen", L"画面に触れたときに振動"), &s_->Touch.On);
        Strength("touchstrength", &s_->Touch.Strength);
        Styles("touchstyle", &s_->Touch.Kind);
        (void)u_->Slide("interval", 0, L(L"Shortest interval", L"最短の間隔"), &s_->Touch.IntervalMs, 15, 250, Ui::Unit(L"ms", 5));
        g.Note(L(L"Only the first contact counts. Swiping and scrolling do not vibrate.", L"触れた瞬間だけ振動します。スワイプやスクロール中は振動しません。"));
        (void)u_->Check("mouse", L(L"Mouse clicks too", L"マウスのクリックでも振動"), &s_->Touch.Mouse);
    }
    void Typing()
    {
        Gui& g = *g_;
        g.Section(L(L"Typing", L"キー入力"), 1);
        (void)u_->Check("keys", L(L"Vibrate on every key press", L"キーを押すたびに振動"), &s_->Keys.On);
        Strength("keystrength", &s_->Keys.Strength);
        Styles("keystyle", &s_->Keys.Kind);
        g.Note(L(L"Held keys vibrate once. On the touch keyboard, touch and key are felt as one. What you type is never stored or sent.",
                 L"押しっぱなしは 1 回だけ。タッチキーボードではタッチと入力を 1 回にまとめます。入力した内容の保存や送信はしません。"));
    }
    void Pads()
    {
        Gui& g = *g_;
        g.Section(L(L"Effects", L"エフェクト"), 0);
        Strength("teststrength", &s_->Tester.Strength);
        struct Pad { const wchar_t* Name; Hit::Kind Kind; unsigned Effect; };
        static constexpr Pad kPads[] = {{L"TICK", Hit::Kind::Effect, EPIHAP_EFFECT_TICK}, {L"CLICK", Hit::Kind::Effect, EPIHAP_EFFECT_CLICK}, {L"HEAVY", Hit::Kind::Effect, EPIHAP_EFFECT_HEAVY},
                                        {L"DOUBLE", Hit::Kind::Effect, EPIHAP_EFFECT_DOUBLE}, {L"THUD", Hit::Kind::Effect, EPIHAP_EFFECT_THUD}, {L"BUZZ 200", Hit::Kind::Buzz, 0}};
        Rect row = {};
        for (int i = 0; i < static_cast<int>(std::size(kPads)); ++i) {
            if (i % 3 == 0) row = g.Row(48, 6);
            if (g.Button(Gui::Id("pad", i), Gui::Cell(row, i % 3, 3, 6), kPads[i].Name, false, n_->Connected)) Play(kPads[i].Kind, kPads[i].Effect);
        }
        if (g.Button(Gui::Id("stop"), g.Row(40), L"STOP", false, n_->Connected)) Play(Hit::Kind::Stop, 0);
    }
    void Driver()
    {
        Gui& g = *g_;
        if (!n_->Connected) return;
        g.Section(L(L"Driver", L"ドライバー"), 1);
        const motor::DevStatus& d = n_->Status;
        const bool unknown = d.Blocked == EPIHAP_BLOCK_NOT_PROBED;
        u_->Line(L(L"Verdict", L"判定"), d.Blocked == 0 ? L"SAFE_TO_DRIVE" : unknown ? L(L"checked at the first play", L"最初の再生時に確認") : Ui::Print(L"BLOCKED 0x%04X", d.Blocked),
                 d.Blocked == 0 ? color::Success : unknown ? color::Primary : color::SignalText);
        u_->Line(L(L"Played", L"再生回数"), std::to_wstring(d.Plays));
        u_->Line(L(L"Fault register", L"フォルト"), Ui::Print(L"0x%02X", d.Fault), (d.Fault & 4) != 0 ? color::SignalText : color::Primary);
        u_->Line(L(L"SPMI errors", L"SPMI エラー"), std::to_wstring(d.BusErrors), d.BusErrors ? color::SignalText : color::Primary);
        u_->Line(L(L"Watchdog stops", L"ウォッチドッグ停止"), std::to_wstring(d.WatchdogStops), d.WatchdogStops ? color::SignalText : color::Primary);
        u_->Line(L(L"Left out (rate, heat)", L"省いた回数（間隔・発熱）"), std::to_wstring(n_->Skipped));
        g.EndLines();
    }
    void Play(Hit::Kind kind, unsigned effect)
    {
        Hit h;
        h.What = kind;
        h.Effect = effect;
        h.Ms = 200;
        h.Strength = s_->Tester.Strength;
        u_->Out.Play = h;
    }

    Ui* u_ = nullptr;
    Gui* g_ = nullptr;
    motor::Settings* s_ = nullptr;
    const motor::Snapshot* n_ = nullptr;
    double rippleAt_ = -1e9;
    uint32_t hits_ = 0;
};

} // namespace app
} // namespace epi
