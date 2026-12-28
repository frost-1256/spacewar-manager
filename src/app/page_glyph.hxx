// SPDX-License-Identifier: MIT
//
// The Glyph lights: a picture of the back of the phone, and all modes of EpiGlyph Studio.
#pragma once
#include "ui.hxx"

namespace epi {
namespace app {

constexpr uint32_t Lamp(uint32_t index) { return glyph::kLampMap[index].Channel; }

class GlyphPage {
public:
    void Run(Ui& u)
    {
        u_ = &u;
        g_ = &u.G;
        s_ = &u.S.Glyph;
        n_ = &u.M.Glyph;
        Modes();
        Preview();
        if (s_->On) switch (s_->ActiveMode) {
        case Mode::Passthrough: Windows(); break;
        case Mode::Manual: Manual(); break;
        case Mode::Raw: Raw(); break;
        case Mode::Effect: Effects(); break;
        case Mode::Battery: Battery(); break;
        case Mode::Music: Music(); break;
        default: Sequence(); break;
        }
        Output();
        Presets();
    }
    // The picture moves now.
    static bool Moving(const led::Settings& s, const led::Snapshot& n)
    {
        if (!s.On) return false;
        switch (s.ActiveMode) {
        case led::Mode::Passthrough: return n.Connected;
        case led::Mode::Effect: case led::Mode::Music: return true;
        case led::Mode::Battery: return n.Power.Charging || n.Power.Percent <= 15;
        case led::Mode::Sequence: return n.Playing;
        default: return false;
        }
    }

private:
    using Mode = led::Mode;
    using Effect = led::Effect;
    using MusicStyle = led::MusicStyle;
    using Levels = led::Levels;
    using DevResult = led::DevResult;
    using DevStatus = led::DevStatus;
    using PowerInfo = led::PowerInfo;
    using AudioFeatures = led::AudioFeatures;
    static constexpr uint32_t kChannels = glyph::kChannels, kMaxSteps = led::kMaxSteps;
    static constexpr float kRadiusControl = ui::kRadiusControl;
    static Rect Inset(const Rect& r, float d) { return ui::Inset(r, d); }
    static Rect MakeRect(float x, float y, float w, float h) { return ui::MakeRect(x, y, w, h); }
    static bool Contains(const Rect& r, float x, float y) { return ui::Contains(r, x, y); }

    const wchar_t* L(const wchar_t* english, const wchar_t* japanese) const { return u_->L(english, japanese); }
    void Card(const wchar_t* title, int column = 1) { g_->Section(title, column); }
    template <class T> void Slide(const char* id, int index, const std::wstring& label, T* value, int lo, int hi, const SliderStyle& style = {}, const std::wstring& note = {}) { (void)u_->Slide(id, index, label, value, lo, hi, style, note); }
    void Check(const char* id, const wchar_t* label, bool* value) { u_->Changed(g_->Toggle(Gui::Id(id), g_->Row(40, 4), label, value)); }

    void Modes()
    {
        Gui& g = *g_;
        Card(L(L"Mode", L"モード"), 0);
        const wchar_t* const names[] = {L(L"Off", L"オフ"), L(L"Dynamic Lighting", L"動的ライティング"), L(L"Solid", L"点灯"), L(L"Battery gauge", L"バッテリー"),
                                        L(L"Music sync", L"音楽シンク"), L(L"Pattern", L"パターン"), L(L"Sequencer", L"シーケンサー"), L(L"Raw 16ch", L"RAW 16ch")};
        const Mode modes[] = {Mode::Count, Mode::Passthrough, Mode::Manual, Mode::Battery, Mode::Music, Mode::Effect, Mode::Sequence, Mode::Raw};
        int on = 0;
        for (int i = 1; i < 8; ++i) if (s_->On && modes[i] == s_->ActiveMode) on = i;
        const int pressed = u_->Pick("glyphmode", names, 8, on, g.Width() >= 520 ? 4 : 2, 38);
        if (pressed >= 0) {
            s_->On = pressed != 0;
            if (pressed != 0) s_->ActiveMode = modes[pressed];
            u_->Changed();
        }
        Slide("master", 0, L(L"Brightness", L"明るさ"), &s_->Master, 0, 100, Ui::Unit(L"%", 5));
        if (s_->On && (s_->ActiveMode == Mode::Passthrough || s_->ActiveMode == Mode::Raw || (s_->ActiveMode == Mode::Sequence && s_->Seq.Exact)))
            g.Note(L(L"Not used in this mode.", L"このモードでは使いません。"));
    }
    void Windows()
    {
        Gui& g = *g_;
        Card(L(L"Windows Dynamic Lighting", L"Windows の動的ライティング"));
        g.Note(L(L"Windows controls the lights as a LampArray. Effects and colors: Settings > Personalization > Dynamic Lighting.",
                 L"ライトは LampArray として Windows が制御します。色と効果は「設定 > 個人用設定 > 動的ライティング」で選べます。"));
        if (!n_->Connected) return;
        const DevStatus& d = n_->Status;
        u_->Line(L(L"Virtual HID device", L"仮想 HID デバイス"), d.LampArray ? L(L"running", L"動作中") : L(L"not started", L"停止"), d.LampArray ? color::Success : color::SignalText);
        u_->Line(L(L"Control", L"制御元"), d.Direct ? L(L"another program", L"別のプログラム") : d.HidHost ? L"Windows" : L(L"nobody", L"なし"));
        u_->Line(L(L"HID reports", L"HID レポート"), std::to_wstring(d.HidReports));
        u_->Line(L(L"I2C transfers / errors", L"I2C 転送 / エラー"), std::to_wstring(d.Transfers) + L" / " + std::to_wstring(d.Failures), d.Failures ? kAmber : color::Primary);
        g.EndLines();
    }
    void Output()
    {
        Gui& g = *g_;
        Card(L(L"Output", L"出力"));
        if (!n_->Connected || n_->LiveCurrents) Slide("current", 0, L(L"Global current", L"全体の電流"), &s_->Current, 1, glyph::kGlobalCurrentMax, {}, Ui::Print(L"GCCR 0x%02X", s_->Current));
        else g.Note(L(L"Global current: needs driver 1.0.0.2.", L"全体の電流の変更にはドライバー 1.0.0.2 が必要です。"));
        Check("gamma", L(L"Gamma 2.2 (even steps for the eye)", L"ガンマ 2.2（目に自然な明るさの変化）"), &s_->Gamma);
        Check("release", L(L"On exit: give the lights back to Windows", L"終了時に Windows へ制御を返す（オフ: 消灯）"), &s_->ReleaseOnExit);
    }

    static bool Bit(uint32_t mask, uint32_t bit) { return ((mask >> bit) & 1) != 0; }

    struct Zone { const wchar_t* English; const wchar_t* Japanese; uint32_t Mask; };
    static constexpr Zone kZones[6] = {
        {L"Camera", L"カメラ", glyph::kMaskCamera}, {L"Diagonal", L"斜めライン", glyph::kMaskDiagonal}, {L"Ring", L"リング", glyph::kMaskRing},
        {L"Bar", L"バー", glyph::kMaskBar}, {L"Dot", L"ドット", glyph::kMaskDot}, {L"Red LED", L"赤LED", glyph::kMaskRed}};
    // From the camera to the dot, as on the phone.
    static constexpr uint32_t kOrder[16] = {Lamp(0), Lamp(1), Lamp(2), Lamp(3), Lamp(4), Lamp(5), Lamp(14), Lamp(13), Lamp(12), Lamp(11), Lamp(10), Lamp(9), Lamp(8), Lamp(7), Lamp(6), glyph::kChannelRed};

    std::wstring ChannelName(uint32_t channel) const
    {
        for (uint32_t i = 0; i < glyph::kLamps; ++i) {
            if (glyph::kLampMap[i].Channel != channel) continue;
            if (i == glyph::kLampCamera) return L(L"A1 Camera", L"A1 カメラ");
            if (i == glyph::kLampDiagonal) return L(L"B1 Diagonal", L"B1 斜めライン");
            if (i == glyph::kLampDot) return L(L"E1 Dot", L"E1 ドット");
            if (i >= glyph::kLampBar) return std::wstring(L"D1_") + std::to_wstring(i - glyph::kLampBar + 1) + L(L" Bar", L" バー");
            const wchar_t* en[] = {L"C1 top right", L"C2 top left", L"C3 bottom left", L"C4 bottom right"};
            const wchar_t* ja[] = {L"C1 右上", L"C2 左上", L"C3 左下", L"C4 右下"};
            return L(en[i - glyph::kLampRing], ja[i - glyph::kLampRing]);
        }
        return channel == glyph::kChannelRed ? L(L"Red LED", L"赤LED") : L(L"(no LED)", L"(LEDなし)");
    }
    static std::wstring Ch(uint32_t channel) { return L"ch" + std::to_wstring(channel); }

    // How bright a level looks: current and scaling count too.
    float Light(uint32_t channel, uint16_t level) const
    {
        const float current = static_cast<float>(n_->LiveCurrents ? n_->Currents.Current : n_->Connected ? n_->Status.Current : s_->Current) / glyph::kGlobalCurrentMax;
        const float scaling = n_->LiveCurrents && glyph::kScaling[channel] ? static_cast<float>(n_->Currents.Active[channel]) / glyph::kScaling[channel] : 1.0f;
        return std::pow(std::clamp(static_cast<float>(level) / glyph::kMaxLevel * current * scaling, 0.0f, 1.0f), 1 / 2.2f);
    }

    // --- The phone ------------------------------------------------------------------------
    uint32_t* ActiveMask()
    {
        if (!s_->On) return nullptr;
        return s_->ActiveMode == Mode::Effect ? &s_->Fx.Mask : s_->ActiveMode == Mode::Music ? &s_->Music.Mask : nullptr;
    }
    Levels* ActiveLevels()
    {
        if (!s_->On) return nullptr;
        switch (s_->ActiveMode) {
        case Mode::Manual: return &s_->Manual;
        case Mode::Raw: return &s_->Raw.Level;
        case Mode::Sequence: return n_->Playing || Step() >= s_->Seq.Steps.size() ? nullptr : &s_->Seq.Steps[Step()];
        default: return nullptr;
        }
    }
    uint32_t Step() const { return u_->Out.Transport ? u_->Out.Step : std::min(n_->Step, static_cast<uint32_t>(std::max<size_t>(1, s_->Seq.Steps.size()) - 1)); }

    void Tap(int channel)
    {
        if (channel < 0) return;
        selected_ = channel;
        const uint32_t c = static_cast<uint32_t>(channel);
        if (uint32_t* mask = ActiveMask()) {
            if (s_->ActiveMode == Mode::Music && c == glyph::kChannelRed) s_->Music.RedBeat = !s_->Music.RedBeat;
            else *mask ^= 1u << c;
            u_->Changed();
        } else if (Levels* levels = ActiveLevels()) {
            uint16_t& level = (*levels)[c];
            const uint16_t on = s_->ActiveMode == Mode::Sequence ? static_cast<uint16_t>(brush_) : last_[c] ? last_[c] : glyph::kMaxLevel;
            if (level) { last_[c] = level; level = 0; } else level = on;
            u_->Changed();
        }
    }

    bool Live() const
    {
        if (!s_->On) return false;
        switch (s_->ActiveMode) {
        case Mode::Effect: return true;
        case Mode::Music: return n_->Audio.Bar() > 0;
        case Mode::Battery: return n_->Power.Charging;
        case Mode::Sequence: return n_->Playing;
        default: return false;
        }
    }

    // The phone with its lights, and the small ones of the bar again, large enough for a finger.
    void Preview()
    {
        Gui& g = *g_;
        Card(L(L"Preview", L"プレビュー"), 0);
        if (!n_->Connected) u_->NotConnected(L(L"Install the EpiGlyph driver to light the LEDs. Everything can be tried in this preview.", L"EpiGlyph ドライバーを入れると LED が光ります。このプレビューでは動作を試せます。"));
        else if (n_->LastResult != DevResult::Ok || !n_->Status.Ready) g.Note(L(L"The LED chip does not answer.", L"LED チップが応答しません。"), color::SignalText);
        const Rect r = g.Row(g.Width() >= 420 ? 380.0f : 330.0f, 4);
        constexpr float kColumn = 66, kCallout = 44;
        float y = r.top;
        const auto readout = [&](const wchar_t* label, const std::wstring& value) {
            g.Label(ui::MakeRect(r.left, y, kColumn, 14), label, 10);
            g.Dots(r.left, y + 17, value, 2.3f);
            y += 50;
        };
        readout(L"GCCR", std::to_wstring(n_->LiveCurrents ? n_->Currents.Current : n_->Connected ? n_->Status.Current : s_->Current));
        if (s_->On) switch (s_->ActiveMode) {
        case Mode::Effect: readout(L"HZ", Ui::Print(L"%.1f", static_cast<double>(s_->Fx.Speed))); break;
        case Mode::Battery: if (n_->Power.Percent >= 0) readout(L"BAT %", std::to_wstring(n_->Power.Percent)); break;
        case Mode::Music: readout(L"DB", Ui::Print(L"%.0f", static_cast<double>(std::max(-99.0f, n_->Audio.RmsDb)))); break;
        case Mode::Sequence: readout(L"STEP", std::to_wstring(Step() + 1)); break;
        case Mode::Manual: readout(L"MAX %", std::to_wstring(s_->Master)); break;
        default: break;
        }
        if (Live()) {
            g.Circle({r.left + 4, y + 7}, 4, color::Signal);
            g.Label(ui::MakeRect(r.left + 14, y, kColumn, 14), L"LIVE", 10, color::Primary);
        }

        phone_.Place(Rect{r.left + kColumn, r.top, r.right - kCallout - 14, r.bottom});
        std::array<float, kChannels> light;
        for (uint32_t i = 0; i < kChannels; ++i) light[i] = Light(i, n_->Shown[i]);
        uint32_t enabled = glyph::kMaskChannels;
        if (const uint32_t* mask = ActiveMask()) enabled = *mask | (s_->ActiveMode == Mode::Music && s_->Music.RedBeat ? glyph::kMaskRed : 0);
        if (g.Visible(r)) phone_.Draw(g, light, enabled, selected_);
        const Gui::Press p = g.Area(Gui::Id("phone"), phone_.Bounds());
        if (p.Clicked) Tap(phone_.Hit(g.PointerX(), g.PointerY()));

        const float x = r.right - kCallout, height = std::min(36.0f, (r.bottom - r.top) / 9.4f);
        y = (r.top + r.bottom - 9.4f * height) / 2;
        for (int i = 8; i >= 0; --i) {
            const uint32_t channel = i ? glyph::kLampMap[glyph::kLampBar + i - 1].Channel : Lamp(glyph::kLampDot);
            if (i == 0) y += 0.4f * height;
            const Rect cell = ui::MakeRect(x, y, kCallout, height - 4);
            y += height;
            const Gui::Press cellPress = g.Area(Gui::Id("callout", i), cell);
            if (cellPress.Clicked) Tap(static_cast<int>(channel));
            const float a = light[channel];
            const bool chosen = selected_ == static_cast<int>(channel);
            g.Fill(cell, color::Bg, ui::kRadiusControl);
            g.Fill(cell, color::Display, ui::kRadiusControl, a);
            g.Frame(cell, chosen ? color::Display : Bit(enabled, channel) ? color::Line2 : color::Raised, ui::kRadiusControl, chosen ? 2.0f : 1.0f);
            g.Mono(cell, i ? L"D" + std::to_wstring(i) : L"E1", 11, a > 0.42f ? color::Bg : Bit(enabled, channel) ? color::Primary : color::Muted, Align::Center);
        }

        std::wstring hint = L" ";
        if (selected_ >= 0) {
            const uint32_t c = static_cast<uint32_t>(selected_);
            hint = Ch(c) + L"  " + ChannelName(c) + L"  PWM " + std::to_wstring(n_->Shown[c]);
        } else if (ActiveMask()) hint = L(L"Tap a light to include it or leave it out", L"タップで対象の LED を選択");
        else if (ActiveLevels()) hint = L(L"Tap a light to switch it", L"タップで LED をオン／オフ");
        g.Fit(g.Row(18, 2), hint, 12, color::Secondary, Align::Center);
    }

    std::wstring PwmNote(uint32_t channel) const { return Ch(channel) + L" \u2192 PWM " + std::to_wstring(n_->Shown[channel]); }

    void Manual()
    {
        Gui& g = *g_;
        Card(L(L"Zones", L"ゾーン"));
        for (int z = 0; z < 6; ++z) {
            int level = 0;
            for (uint32_t c = 0; c < kChannels; ++c) if (Bit(kZones[z].Mask, c)) level = std::max<int>(level, s_->Manual[c]);
            if (!g.Slider(Gui::Id("zone", z), L(kZones[z].English, kZones[z].Japanese), &level, 0, glyph::kMaxLevel)) continue;
            for (uint32_t c = 0; c < kChannels; ++c) if (Bit(kZones[z].Mask, c)) s_->Manual[c] = static_cast<uint16_t>(level);
            u_->Changed();
        }
        AllButtons(&s_->Manual, glyph::kMaskWhite);
        Card(L(L"Every LED (0 to 4095)", L"LED個別(0〜4095)"));
        for (const uint32_t c : kOrder) {
            SliderStyle style;
            style.Selected = selected_ == static_cast<int>(c);
            Slide("manual", static_cast<int>(c), ChannelName(c), &s_->Manual[c], 0, glyph::kMaxLevel, style, PwmNote(c));
        }
    }
    void AllButtons(Levels* levels, uint32_t mask)
    {
        const Rect row = g_->Row(38);
        const wchar_t* names[3] = {L(L"All off", L"全消灯"), L(L"All 50 %", L"全部50%"), L(L"All 100 %", L"全部100%")};
        const uint16_t values[3] = {0, 2048, glyph::kMaxLevel};
        for (int i = 0; i < 3; ++i) {
            if (!g_->Button(Gui::Id("all", i), Gui::Cell(row, i, 3), names[i])) continue;
            for (uint32_t c = 0; c < kChannels; ++c) if (i == 0 || Bit(mask, c)) (*levels)[c] = values[i];
            u_->Changed();
        }
    }

    void Raw()
    {
        Gui& g = *g_;
        Card(L(L"Hardware units", L"ハードウェア最小単位"));
        g.Note(L(L"PWM (BR register, 1/4096 steps) and DC current (SL register, 1/255 steps), written as they are. Gamma and master do not apply. The driver limits every LED to its stock current.",
                 L"PWM(BRレジスタ、1/4096刻み)とDC電流(SLレジスタ、1/255刻み)をそのまま書き込みます。ガンマとマスターは無効です。各LEDの電流は、ドライバーが純正の最大値までに制限します。"));
        AllButtons(&s_->Raw.Level, glyph::kMaskWhite | glyph::kMaskRed);
        const Rect row = g.Row(38);
        if (g.Button(Gui::Id("stock"), Gui::Cell(row, 0, 2), L(L"Reset to stock scaling", L"SLを純正値に戻す"), false, n_->LiveCurrents || !n_->Connected)) { s_->ResetScaling(); u_->Changed(); }
        const Rect toggle = Gui::Cell(row, 1, 2);
        u_->Changed(g.Toggle(Gui::Id("unused"), toggle, L(L"Show ch5, ch17", L"ch5・ch17も表示"), &s_->Raw.ShowUnused));
        if (n_->Connected && !n_->LiveCurrents) g.Note(L(L"DC current needs driver 1.0.0.2.", L"DC電流の変更にはドライバー1.0.0.2が必要です。"), color::SignalText);
        const int current = n_->LiveCurrents ? n_->Currents.Current : s_->Current;
        for (uint32_t c = 0; c < kChannels; ++c) {
            if (Bit(glyph::kMaskUnused, c) && !s_->Raw.ShowUnused) continue;
            wchar_t text[96];
            const int limit = glyph::MaxScaling(c, static_cast<uint32_t>(current));
            const int active = std::min<int>(s_->Raw.Scaling[c], limit);
            const double share = glyph::kScaling[c] ? 100.0 * current * active * s_->Raw.Level[c] / (glyph::kGlobalCurrentMax * glyph::kScaling[c] * 4095.0) : 0.0;
            const Rect title = g.Row(20, 2);
            g.Fill(Rect{title.left, title.top - 3, title.right, title.top - 2}, color::Line);
            if (selected_ == static_cast<int>(c)) g.Fill(Rect{title.left - 8, title.top + 3, title.left - 6, title.bottom - 3}, color::Display);
            g.Fit(Rect{title.left, title.top, title.right - 130, title.bottom}, Ch(c) + L"  " + ChannelName(c), 13, color::Display, Align::Left, true);
            swprintf_s(text, L(L"%.2f%% of stock", L"純正最大の %.2f%%"), share);
            g.Mono(title, text, 11, color::Secondary, Align::Right);
            swprintf_s(text, L"BR 0x%02X/%02X", glyph::BrLow(c), glyph::BrLow(c) + 1);
            Slide("rawpwm", static_cast<int>(c), L"PWM", &s_->Raw.Level[c], 0, glyph::kMaxLevel, {}, text);
            SliderStyle style;
            style.Mark = limit;
            swprintf_s(text, L(L"SL 0x%02X  limit %d", L"SL 0x%02X  上限 %d"), glyph::SlReg(c), limit);
            Slide("rawsl", static_cast<int>(c), L(L"DC current", L"DC電流"), &s_->Raw.Scaling[c], 0, 255, style, text);
        }
    }

    void ZoneChips(uint32_t* mask, bool red)
    {
        Gui& g = *g_;
        Card(L(L"Lights that take part", L"光らせるゾーン"));
        const int count = red ? 6 : 5;
        Rect row{};
        for (int z = 0; z < count; ++z) {
            if (z % 3 == 0) row = g.Row(36, 6);
            const uint32_t zone = kZones[z].Mask;
            if (!g.Button(Gui::Id("chip", z), Gui::Cell(row, z % 3, 3, 6), L(kZones[z].English, kZones[z].Japanese), (*mask & zone) != 0)) continue;
            *mask = (*mask & zone) != 0 ? *mask & ~zone : *mask | zone;
            u_->Changed();
        }
        g.Note(L(L"Single LEDs: tap them on the phone.", L"LED 単位の指定は、本体の図をタップ。"));
    }

    void Effects()
    {
        Gui& g = *g_;
        auto& fx = s_->Fx;
        const wchar_t* names[7] = {L(L"Breathing", L"ブリージング"), L(L"Ring spinner", L"リング回転"), L(L"Wave", L"ウェーブ"), L(L"Bar bounce", L"バーバウンス"),
                                   L(L"Strobe", L"ストロボ"), L(L"Pulse", L"パルス"), L(L"Twinkle", L"きらめき")};
        Card(L(L"Effect", L"エフェクト"));
        Rect row{};
        const int perRow = g.Width() >= 480 ? 4 : 2;
        for (int i = 0; i < 7; ++i) {
            if (i % perRow == 0) row = g.Row(38, 6);
            if (g.Button(Gui::Id("fx", i), Gui::Cell(row, i % perRow, perRow, 6), names[i], static_cast<int>(fx.Kind) == i)) { fx.Kind = static_cast<Effect>(i); u_->Changed(); }
        }
        SliderStyle speed;
        speed.Decimals = 2;
        speed.Log = true;
        speed.Unit = L"/s";
        int cycles = static_cast<int>(std::lround(fx.Speed * 100));
        if (g.Slider(Gui::Id("speed"), L(L"Speed", L"速さ"), &cycles, 5, 800, speed)) { fx.Speed = static_cast<float>(cycles) / 100; u_->Changed(); }
        Slide("fxmin", 0, L(L"Minimum brightness", L"最小の明るさ"), &fx.Min, 0, 100, Ui::Unit(L"%"));
        Slide("fxmax", 0, L(L"Maximum brightness", L"最大の明るさ"), &fx.Max, 0, 100, Ui::Unit(L"%"));
        const wchar_t* spread = fx.Kind == Effect::Spinner ? L(L"Tail length", L"尾の長さ") : fx.Kind == Effect::Bounce ? L(L"Width", L"光の幅")
                              : fx.Kind == Effect::Twinkle ? L(L"Density", L"きらめきの数") : L(L"Phase spread", L"位相のずれ");
        Slide("fxspread", 0, spread, &fx.Spread, 0, 100, Ui::Unit(L"%"));
        Check("fxreverse", L(L"Reverse", L"逆方向"), &fx.Reverse);
        if (fx.Kind == Effect::Strobe && fx.Speed > 3)
            g.Note(L(L"Flashes faster than 3 per second can cause seizures in people with photosensitive epilepsy.", L"1秒に3回を超える点滅は、光過敏性発作を起こすおそれがあります。"), color::SignalText);
        ZoneChips(&fx.Mask, true);
    }

    void Battery()
    {
        Gui& g = *g_;
        Card(L(L"Battery gauge", L"バッテリーゲージ"));
        const PowerInfo& p = n_->Power;
        const Rect row = g.Row(52);
        g.Dots(row.left, row.top + 4, p.Percent < 0 ? L"--%" : std::to_wstring(p.Percent) + L"%", 6);
        g.Text(row, p.Percent < 0 ? L(L"no battery", L"バッテリーなし") : p.Charging ? L(L"charging", L"充電中") : L(L"on battery", L"バッテリー駆動"), 14, p.Charging ? color::Success : color::Secondary, Align::Right);
        Slide("batlevel", 0, L(L"Brightness", L"明るさ"), &s_->Battery.Level, 1, 100, Ui::Unit(L"%"));
        Check("batdot", L(L"Dot pulses while charging", L"充電中にドットを点滅"), &s_->Battery.PulseDot);
        Check("batring", L(L"Ring pulses while charging", L"充電中にリングを点滅"), &s_->Battery.PulseRing);
        Check("batred", L(L"Red LED blinks at 15 % or less", L"15%以下で赤LEDを点滅"), &s_->Battery.LowRed);
    }

    void Music()
    {
        Gui& g = *g_;
        auto& m = s_->Music;
        Card(L(L"Music sync", L"音楽シンク"));
        Check("batteryWhenSilent", L(L"Show battery gauge when silent", L"無音時はバッテリー表示に切り替え"), &m.BatteryWhenSilent);
        const wchar_t* names[4] = {L"HYPER SPLIT", L"VU + BEAT", L"WHOLE STROBE", L"WAVE PULSE"};
        const int perRow = g.Width() >= 480 ? 4 : 2;
        Rect row{};
        for (int i = 0; i < 4; ++i) {
            if (i % perRow == 0) row = g.Row(42, 6);
            if (g.Button(Gui::Id("style", i), Gui::Cell(row, i % perRow, perRow, 6), names[i], static_cast<int>(m.Style) == i)) { m.Style = static_cast<MusicStyle>(i); u_->Changed(); }
        }
        const wchar_t* notes[4] = {
            L(L"Kick: ring, turning with every hit. Snare and voice: camera and diagonal. Hi-hat: dot. Bar: overall punch.", L"キック: リング(1発ごとに回転) / スネアと声: カメラと斜め / ハイハット: ドット / バー: 全体の勢い"),
            L(L"Bar: fast level meter. Ring, camera and diagonal explode on the beat.", L"バーが高速メーター。リング・カメラ・斜めはビートで一気に光ります。"),
            L(L"Everything flashes together on beats and surges, and is dark in between.", L"ビートと音の盛り上がりで全体が一斉に光り、合間は真っ暗になります。"),
            L(L"Every beat sends a pulse from the dot up the bar and the ring to the camera.", L"ビートごとに、光がドットからバー、リング、カメラへ駆け上がります。")};
        g.Note(notes[static_cast<int>(m.Style)]);
        g.Note(L(L"Fast flashing light. It can cause seizures in people with photosensitive epilepsy.", L"激しく点滅します。光過敏性発作を起こすおそれがあります。"), color::SignalText);

        // Live meters.
        const Rect meter = g.Row(64);
        g.Fill(meter, color::Bg, kRadiusControl);
        g.Frame(meter, color::Line, kRadiusControl);
        const AudioFeatures& a = n_->Audio;
        const float bars[12] = {a.Bands[0], a.Bands[1], a.Bands[2], a.Bands[3], a.Bands[4], a.Bands[5], a.Bands[6], a.Bands[7], a.Bar(), a.Kick, a.Snare, a.Hat};
        const wchar_t* labels[12] = {L"63", L"133", L"282", L"596", L"1.3k", L"2.7k", L"5.6k", L"12k", L"PUNCH", L"KICK", L"SNARE", L"HAT"};
        for (int i = 0; i < 12; ++i) {
            const Rect cell = Gui::Cell(Inset(meter, 6), i, 12, 4);
            const float height = (cell.bottom - cell.top - 14) * bars[i];
            g.Fill(Rect{cell.left, cell.bottom - 14 - std::max(1.5f, height), cell.right, cell.bottom - 14}, i < 8 ? color::Display : color::Secondary);
            g.Mono(Rect{cell.left - 4, cell.bottom - 13, cell.right + 4, cell.bottom}, labels[i], g.Width() >= 480 ? 9.0f : 7.5f, color::Secondary, Align::Center);
        }
        if (a.Beat > 0.3f) g.Circle({meter.right - 10, meter.top + 10}, 3.5f, color::Signal);
        wchar_t db[32];
        swprintf_s(db, L"   %.0f dB", std::max(-120.0f, a.RmsDb));
        g.Note(u_->M.AudioText + db);

        Slide("punch", 0, L(L"Punch (contrast)", L"パンチ(激しさ)"), &m.Punch, 0, 100, Ui::Unit(L"%"));
        Check("autogain", L(L"Automatic gain (AGC) per band", L"自動ゲイン(AGC、帯域ごと)"), &m.AutoGain);
        Check("redbeat", L(L"Red LED flashes with big beats", L"強いビートで赤LEDを光らせる"), &m.RedBeat);
        Slide("gain", 0, L(L"Sensitivity", L"感度"), &m.GainDb, -24, 36, Ui::Unit(L"dB"));
        Slide("gate", 0, L(L"Noise gate", L"ノイズゲート"), &m.GateDb, -90, -10, Ui::Unit(L"dB"));
        Slide("attack", 0, L(L"Attack", L"アタック"), &m.AttackMs, 1, 300, Ui::Unit(L"ms", 1, true));
        Slide("decay", 0, L(L"Decay", L"ディケイ"), &m.DecayMs, 20, 1000, Ui::Unit(L"ms", 1, true));
        Slide("floor", 0, L(L"Base brightness", L"無音時の明るさ"), &m.Floor, 0, 100, Ui::Unit(L"%"));
        Slide("musicmax", 0, L(L"Maximum brightness", L"最大の明るさ"), &m.Max, 0, 100, Ui::Unit(L"%"));
        if (m.Style == MusicStyle::HyperSplit) Check("spectrum", L(L"Bar shows the spectrum (off: punch)", L"バーをスペクトラム表示(オフ: 勢い)"), &m.SpectrumBar);
        if (m.Style == MusicStyle::VuBeat || (m.Style == MusicStyle::HyperSplit && !m.SpectrumBar)) Check("hold", L(L"Peak hold on the level meter", L"音量メーターのピークホールド"), &m.PeakHold);
        ZoneChips(&m.Mask, false);
    }
    // --- Sequencer ------------------------------------------------------------------------
    void Go(bool playing, uint32_t step)
    {
        u_->Out.Transport = true;
        u_->Out.Playing = playing;
        u_->Out.Step = step;
        follow_ = true;
    }
    void Sequence()
    {
        Gui& g = *g_;
        auto& q = s_->Seq;
        if (q.Steps.empty()) q.Steps.resize(1);
        uint32_t count = static_cast<uint32_t>(q.Steps.size());
        Card(L(L"Step sequencer", L"ステップシーケンサー"));
        Rect row = g.Row(40);
        if (g.Button(Gui::Id("play"), Gui::Cell(row, 0, 4), n_->Playing ? L(L"Pause", L"一時停止") : L(L"Play", L"再生"), n_->Playing)) Go(!n_->Playing, !n_->Playing && !q.Loop && Step() + 1 == count ? 0 : Step());
        if (g.Button(Gui::Id("stop"), Gui::Cell(row, 1, 4), L(L"To start", L"先頭へ"))) Go(false, 0);
        if (g.Button(Gui::Id("prev"), Gui::Cell(row, 2, 4), L"\u25C0")) Go(false, (Step() + count - 1) % count);
        if (g.Button(Gui::Id("next"), Gui::Cell(row, 3, 4), L"\u25B6")) Go(false, (Step() + 1) % count);
        int position = static_cast<int>(Step()) + 1;
        if (g.Slider(Gui::Id("position"), L(L"Step", L"ステップ"), &position, 1, static_cast<int>(count), {}, L"/ " + std::to_wstring(count))) Go(false, static_cast<uint32_t>(position - 1));

        Grid();

        SliderStyle brush;
        Slide("brush", 0, L(L"Level for new cells", L"塗るレベル"), &brush_, 1, glyph::kMaxLevel, brush);
        const uint32_t step = std::min(Step(), count - 1);
        if (selected_ >= 0) {
            const uint32_t c = static_cast<uint32_t>(selected_);
            SliderStyle style;
            style.Selected = true;
            int level = q.Steps[step][c];
            const std::wstring where = L(L"step ", L"ステップ") + std::to_wstring(step + 1) + L", " + Ch(c);
            if (g.Slider(Gui::Id("cell"), ChannelName(c), &level, 0, glyph::kMaxLevel, style, where)) {
                q.Steps[step][c] = static_cast<uint16_t>(level);
                u_->Changed();
                if (n_->Playing) Go(false, step);
            }
        }
        row = g.Row(36, 6);
        if (g.Button(Gui::Id("dup"), Gui::Cell(row, 0, 3, 6), L(L"Duplicate step", L"ステップ複製"), false, count < kMaxSteps)) { q.Steps.insert(q.Steps.begin() + step + 1, Levels(q.Steps[step])); Edited(step + 1); }
        if (g.Button(Gui::Id("ins"), Gui::Cell(row, 1, 3, 6), L(L"Insert empty", L"空を挿入"), false, count < kMaxSteps)) { q.Steps.insert(q.Steps.begin() + step + 1, Levels{}); Edited(step + 1); }
        if (g.Button(Gui::Id("del"), Gui::Cell(row, 2, 3, 6), L(L"Delete step", L"ステップ削除"), false, count > 1)) { q.Steps.erase(q.Steps.begin() + step); Edited(std::min(step, count - 2)); }
        count = static_cast<uint32_t>(q.Steps.size());
        row = g.Row(36);
        if (g.Button(Gui::Id("clear"), Gui::Cell(row, 0, 3, 6), L(L"Clear step", L"ステップ消去"))) { q.Steps[std::min(step, count - 1)] = {}; Edited(std::min(step, count - 1)); }
        if (g.Button(Gui::Id("capture"), Gui::Cell(row, 1, 3, 6), L(L"Paste manual", L"マニュアルを貼付"))) { q.Steps[std::min(step, count - 1)] = s_->Manual; Edited(std::min(step, count - 1)); }
        if (g.Button(Gui::Id("clearall"), Gui::Cell(row, 2, 3, 6), sure_ ? L(L"Really clear all?", L"本当に全消去?") : L(L"Clear all", L"全消去"), sure_)) {
            if (sure_) { for (Levels& l : q.Steps) l = {}; Edited(0); }
            sure_ = !sure_;
        }
        int steps = static_cast<int>(count);
        if (g.Slider(Gui::Id("steps"), L(L"Number of steps", L"ステップ数"), &steps, 1, static_cast<int>(kMaxSteps))) { q.Steps.resize(static_cast<size_t>(steps)); Edited(std::min(step, static_cast<uint32_t>(steps) - 1)); }
        SliderStyle ms = Ui::Unit(L"ms", 1, true);
        Slide("stepms", 0, L(L"Time per step", L"1ステップの長さ"), &q.StepMs, 16, 5000, ms);
        Check("loop", L(L"Loop", L"ループ"), &q.Loop);
        Check("smooth", L(L"Fade between steps", L"ステップ間をなめらかに"), &q.Smooth);
        Check("exact", L(L"Exact PWM (no gamma, no master)", L"PWMをそのまま出力(ガンマ・マスターなし)"), &q.Exact);
        row = g.Row(38);
        if (g.Button(Gui::Id("saveseq"), Gui::Cell(row, 0, 2), L(L"Save sequence\u2026", L"シーケンスを保存\u2026"))) u_->Out.Dialog = FileDialog::SaveSequence;
        if (g.Button(Gui::Id("loadseq"), Gui::Cell(row, 1, 2), L(L"Load sequence\u2026", L"シーケンスを開く\u2026"))) u_->Out.Dialog = FileDialog::LoadSequence;
    }
    void Edited(uint32_t step)
    {
        u_->Changed();
        Go(false, step);
    }
    void Grid()
    {
        Gui& g = *g_;
        auto& q = s_->Seq;
        constexpr float kCell = 30, kLine = 25, kHead = 22, kNames = 50;
        const uint32_t count = static_cast<uint32_t>(q.Steps.size()), step = std::min(Step(), count - 1);
        const Rect grid = g.Row(kHead + 16 * kLine);
        const float width = grid.right - grid.left - kNames, x0 = grid.left + kNames;
        const Rect cells{x0, grid.top, grid.right, grid.bottom};
        const float maxOffset = std::max(0.0f, static_cast<float>(count) * kCell - width);
        const Gui::Press p = g.Area(Gui::Id("grid"), cells);
        if (p.Held && g.Touching()) { gridOffset_ -= g.DragX(); follow_ = false; }
        if (n_->Playing || follow_) {
            const float at = static_cast<float>(step) * kCell;
            if (at < gridOffset_ || at + kCell > gridOffset_ + width) gridOffset_ = at - (n_->Playing ? 0 : width / 2);
            follow_ = false;
        }
        gridOffset_ = std::clamp(gridOffset_, 0.0f, maxOffset);

        // Mouse: draw by dragging. Touch: tap.
        const int column = static_cast<int>(std::floor((g.PointerX() - x0 + gridOffset_) / kCell));
        const int line = static_cast<int>(std::floor((g.PointerY() - grid.top - kHead) / kLine));
        const bool inside = column >= 0 && column < static_cast<int>(count) && line >= -1 && line < 16 && Contains(cells, g.PointerX(), g.PointerY());
        const bool draw = !g.Touching() && p.Held;
        if (inside && (p.Clicked && g.Touching() ? true : draw)) {
            if (line >= 0) {
                const uint32_t c = kOrder[line];
                uint16_t& level = q.Steps[static_cast<size_t>(column)][c];
                if (g.PressedNow() || g.Touching()) erase_ = level != 0;
                const uint16_t next = erase_ ? static_cast<uint16_t>(0) : static_cast<uint16_t>(brush_);
                if (level != next && !(level != 0 && !erase_)) { level = next; u_->Changed(); }
                selected_ = static_cast<int>(c);
            }
            if (g.PressedNow() || g.Touching() || line < 0) {
                u_->Out.Transport = true;
                u_->Out.Playing = false;
                u_->Out.Step = static_cast<uint32_t>(column);
            }
        }

        if (!g.Target || !g.Visible(grid)) return;
        for (int i = 0; i < 16; ++i) {
            const uint32_t c = kOrder[i];
            const Rect name = MakeRect(grid.left + 6, grid.top + kHead + static_cast<float>(i) * kLine, kNames - 6, kLine);
            g.Mono(name, ShortName(c), 11, selected_ == static_cast<int>(c) ? color::Display : color::Secondary);
        }
        g.Target->PushAxisAlignedClip(cells, D2D1_ANTIALIAS_MODE_ALIASED);
        const uint32_t first = static_cast<uint32_t>(gridOffset_ / kCell);
        for (uint32_t s = first; s < count && x0 + static_cast<float>(s) * kCell - gridOffset_ < grid.right; ++s) {
            const float x = x0 + static_cast<float>(s) * kCell - gridOffset_;
            if (s == step) g.Fill(MakeRect(x, grid.top, kCell, grid.bottom - grid.top), color::Line2);
            if (s == step && n_->Playing) g.Circle({x + kCell / 2, grid.top + 2.5f}, 2.5f, color::Signal);
            if (s % 4 == 0 && s != 0) g.Fill(MakeRect(x, grid.top + 4, 1, grid.bottom - grid.top - 4), color::Line);
            g.Mono(MakeRect(x, grid.top, kCell, kHead), std::to_wstring(s + 1), 10, s == step ? color::Display : color::Muted, Align::Center);
            for (int i = 0; i < 16; ++i) {
                const uint16_t level = q.Steps[s][kOrder[i]];
                const Rect cell = MakeRect(x + 2, grid.top + kHead + static_cast<float>(i) * kLine + 2, kCell - 4, kLine - 4);
                g.Fill(cell, color::Bg, 4);
                g.Frame(cell, color::Line2, 4);
                if (level) g.Fill(cell, kOrder[i] == glyph::kChannelRed ? color::Signal : color::Display, 4, 0.15f + 0.85f * std::pow(static_cast<float>(level) / glyph::kMaxLevel, 1 / 2.2f));
                if (s == step && static_cast<int>(kOrder[i]) == selected_) g.Frame(cell, color::Display, 4, 2);
            }
        }
        g.Target->PopAxisAlignedClip();
    }
    static std::wstring ShortName(uint32_t channel)
    {
        if (channel == glyph::kChannelRed) return L"RED";
        static constexpr const wchar_t* kNames[] = {L"A1", L"B1", L"C1", L"C2", L"C3", L"C4", L"E1"};
        for (uint32_t i = 0; i < glyph::kLamps; ++i) if (glyph::kLampMap[i].Channel == channel) return i < glyph::kLampBar ? kNames[i] : L"D1_" + std::to_wstring(i - glyph::kLampBar + 1);
        return L"-";
    }

    void Presets()
    {
        Gui& g = *g_;
        Card(L(L"Presets", L"プリセット"));
        const wchar_t* names[6] = {L(L"All off", L"全消灯"), L(L"Soft ambient", L"やわらか間接光"), L(L"Full retail", L"純正フル点灯"), L(L"Battery sync", L"バッテリー"),
                                   L(L"Music sync", L"音楽シンク"), L(L"Red rec only", L"赤LEDのみ")};
        Rect row{};
        for (int i = 0; i < 6; ++i) {
            if (i % 3 == 0) row = g.Row(38, 6);
            if (g.Button(Gui::Id("preset", i), Gui::Cell(row, i % 3, 3, 6), names[i])) { ApplyPreset(i, s_); s_->On = true; u_->Changed(); }
        }
        row = g.Row(38);
        if (g.Button(Gui::Id("save"), Gui::Cell(row, 0, 2), L(L"Save preset\u2026", L"プリセットを保存\u2026"))) u_->Out.Dialog = FileDialog::SavePreset;
        if (g.Button(Gui::Id("load"), Gui::Cell(row, 1, 2), L(L"Load preset\u2026", L"プリセットを開く\u2026"))) u_->Out.Dialog = FileDialog::LoadPreset;
        if (!u_->M.Message.empty()) g.Note(u_->M.Message);
    }

    static void ApplyPreset(int index, led::Settings* s)
    {
        auto manual = [&](uint32_t mask, uint16_t level) {
            s->ActiveMode = Mode::Manual;
            for (uint32_t c = 0; c < kChannels; ++c) s->Manual[c] = Bit(mask, c) ? level : static_cast<uint16_t>(0);
        };
        switch (index) {
        case 0: manual(0, 0); break;
        case 1:
            s->ActiveMode = Mode::Effect;
            s->Fx = {Effect::Breathing, 0.12f, 15, 45, 30, false, glyph::kMaskWhite};
            s->Gamma = true;
            break;
        case 2:
            manual(glyph::kMaskWhite, glyph::kMaxLevel);
            s->Current = glyph::kGlobalCurrentMax;
            s->Master = 100;
            s->ResetScaling();
            break;
        case 3: s->ActiveMode = Mode::Battery; break;
        case 4: s->ActiveMode = Mode::Music; break;
        default: manual(glyph::kMaskRed, glyph::kMaxLevel); break;
        }
    }


    Ui* u_ = nullptr;
    Gui* g_ = nullptr;
    led::Settings* s_ = nullptr;
    const led::Snapshot* n_ = nullptr;
    led::Phone phone_;
    int selected_ = -1, brush_ = glyph::kMaxLevel;
    std::array<uint16_t, kChannels> last_ = {};
    float gridOffset_ = 0;
    bool erase_ = false, sure_ = false, follow_ = false;
};

} // namespace app
} // namespace epi
