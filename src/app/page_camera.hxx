// SPDX-License-Identifier: MIT
//
// The rear LED and the three cameras.
#pragma once
#include "ui.hxx"

namespace epi {
namespace app {

class CameraPage {
public:
    void Run(Ui& u)
    {
        Light(u);
        Cameras(u);
        Strobe(u);
        Status(u);
    }

private:
    static void Light(Ui& u)
    {
        Gui& g = u.G;
        const flash::Snapshot& n = u.M.Flash;
        const bool on = u.M.TorchOn, usable = n.Connected && (on || LightBlock(u.S, u.M) == boost::Block::None);
        g.Section(u.L(L"Rear flashlight", L"背面ライト"), 0);
        if (!n.Connected) u.NotConnected(u.L(L"Install the EpiFlash driver to use the LED.", L"EpiFlash ドライバーを入れると LED を使えます。"));

        const Rect big = g.Row(72, 10);
        const Gui::Press p = g.Area(Gui::Id("torch"), big);
        if (g.Visible(big)) {
            const float dim = p.Hover || p.Held ? 0.85f : 1.0f;
            g.Fill(big, on ? color::Display : color::Raised, ui::kRadiusCard, usable ? dim : 0.6f);
            if (!on) g.Frame(big, color::Line2, ui::kRadiusCard);
            const uint32_t ink = on ? color::Bg : usable ? color::Display : color::Muted;
            g.Icon(big.left + 22, big.top + 22, ui::icon::Torch, 3.1f, ink);
            g.Text(Rect{big.left + 66, big.top + 14, big.right - 12, big.top + 40}, on ? u.L(L"On", L"オン") : u.L(L"Off", L"オフ"), 20, ink, Align::Left, true);
            g.Fit(Rect{big.left + 66, big.top + 40, big.right - 12, big.top + 60}, on ? u.L(L"Tap to switch off", L"タップで消灯") : usable ? u.L(L"Tap to switch on", L"タップで点灯") : u.L(L"Not available now", L"今は使えません"), 12, on ? color::Muted : color::Secondary);
        }
        if (n.Connected && !usable) g.Note(boost::Text(boost::Block::Share, u.Japanese), kAmber);
        if (p.Clicked && usable) u.Out.Flash = flash::Wish{on ? flash::Wish::Kind::Off : flash::Wish::Kind::Torch, u.S.Flash.Ma};

        int ma = u.S.Flash.Ma;
        bool moved = g.Slider(Gui::Id("torchma"), u.L(L"Brightness", L"明るさ"), &ma, flash::kTorchMin, flash::kTorchMax, Ui::Unit(L" mA", flash::kTorchStep));
        const wchar_t* const names[] = {u.L(L"Low 30", L"弱 30"), u.L(L"Med 100", L"中 100"), u.L(L"High 200", L"強 200"), u.L(L"Max 300", L"最大 300")};
        int chosen = -1;
        for (int i = 0; i < 4; ++i) if (flash::kPresets[i] == u.S.Flash.Ma) chosen = i;
        const int preset = u.Pick("torchpreset", names, 4, chosen, 4, 38);
        if (preset >= 0) { ma = flash::kPresets[preset]; moved = true; }
        if (moved) {
            u.S.Flash.Ma = flash::RoundMa(ma);
            u.Changed();
            if (on) u.Out.Flash = flash::Wish{flash::Wish::Kind::Torch, u.S.Flash.Ma};
        }
        g.Note(u.L(L"Goes off by itself after 10 minutes, and when the display goes off. Never look into the LED.", L"10 分後と画面オフ時に自動で消えます。LED を直接のぞき込まないでください。"));
        // The driver may refuse by itself: Battery Share was switched on by another program a moment ago.
        const bool shared = n.Error == flash::kErrorShareOn || (n.Error == ERROR_ACCESS_DENIED && (n.Status.Blocked & EPIFLASH_BLOCK_REVERSE) != 0 && boost::LightTrouble(n.Status) == 0);
        if (n.Connected && n.Error != ERROR_SUCCESS && n.Error != ERROR_BUSY && !(shared && !usable))
            g.Note(shared || n.Error == flash::kErrorUnsure ? std::wstring(boost::Text(shared ? boost::Block::Share : boost::Block::Unknown, u.Japanese))
                   : n.Error == ERROR_ACCESS_DENIED ? u.L(L"The driver did not allow it. See the status below.", L"ドライバーが点灯を止めました。下の状態を見てください。") : Ui::Print(u.L(L"The driver reports error %lu.", L"ドライバーがエラー %lu を返しました。"), n.Error), color::SignalText);
    }

    static void Strobe(Ui& u)
    {
        Gui& g = u.G;
        const flash::Snapshot& n = u.M.Flash;
        g.Section(u.L(L"Flash test", L"フラッシュテスト"), 0);
        const double rest = n.RestUntil - u.Now;
        const bool blocked = LightBlock(u.S, u.M) != boost::Block::None, ready = n.Connected && rest <= 0 && !blocked;
        if (g.Button(Gui::Id("strobe"), g.Row(48, 8), rest > 0 ? u.L(L"Resting\u2026", L"休止中\u2026") : u.L(L"Flash once: 200 mA, 100 ms", L"1 回発光: 200 mA・100 ms"), false, ready)) u.Out.Flash = flash::Wish{flash::Wish::Kind::Strobe, flash::kStrobeMa};
        const Rect bar = g.Row(4, 8);
        g.Fill(bar, color::Raised, 2);
        const float part = rest > 0 ? 1 - std::clamp(static_cast<float>(rest) * 1000 / static_cast<float>(flash::kStrobeMs + flash::kStrobeRestMs), 0.0f, 1.0f) : n.Connected ? 1.0f : 0.0f;
        g.Fill(Rect{bar.left, bar.top, bar.left + (bar.right - bar.left) * part, bar.bottom}, rest > 0 ? color::Signal : color::Display, 2);
        if (n.Connected && blocked) g.Note(boost::Text(boost::Block::Share, u.Japanese), kAmber);
        g.Note(u.L(L"The LED rests for 0.4 seconds after each flash. A flash ends the steady light.", L"発光のたびに LED を 0.4 秒休ませます。点灯中のライトは消えます。"));
    }

    static void Status(Ui& u)
    {
        Gui& g = u.G;
        const flash::Snapshot& n = u.M.Flash;
        if (!n.Connected) return;
        const EPIFLASH_STATUS& s = n.Status;
        g.Section(u.L(L"LED status", L"LED の状態"), 1);
        // The interlock is no error. IN_USE without the light of this app is worth a look.
        const ULONG blocked = s.Blocked & ~EPIFLASH_BLOCK_REVERSE;
        const bool locked = blocked == 0 && LightBlock(u.S, u.M) != boost::Block::None;
        u.Line(u.L(L"Verdict", L"判定"), locked ? std::wstring(u.L(L"Locked, Battery Share is on", L"シェア中のためロック")) : blocked == 0 ? L"SAFE_TO_DRIVE" : Ui::Print(L"BLOCKED 0x%04lX", s.Blocked),
               locked ? color::Primary : blocked == 0 ? color::Success : color::SignalText);
        u.Line(u.L(L"Current", L"電流"), s.Mode == EPIFLASH_MODE_OFF ? std::wstring(u.L(L"off", L"消灯")) : Ui::Print(L"%lu mA", s.CurrentMa), color::Display);
        u.Line(u.L(L"Safety timer", L"安全タイマー"), s.Mode == EPIFLASH_MODE_OFF ? std::wstring(L"\u2013") : Ui::Print(L"%lu:%02lu", s.RemainingMs / 60000, s.RemainingMs / 1000 % 60));
        u.Line(u.L(L"Stopped by faults", L"異常による消灯"), std::to_wstring(s.FaultStops), s.FaultStops ? kAmber : color::Primary);
        u.Line(u.L(L"Last fault", L"最後の異常"), s.LastFault ? Ui::Print(L"0x%08lX", s.LastFault) : std::wstring(u.L(L"none", L"なし")), s.LastFault ? kAmber : color::Primary);
        u.Line(u.L(L"Switched on / bus errors", L"点灯回数 / バスエラー"), std::to_wstring(s.Lights) + L" / " + std::to_wstring(s.BusErrors), s.BusErrors ? kAmber : color::Primary);
        g.EndLines();
    }

    static void Cameras(Ui& u)
    {
        Gui& g = u.G;
        const sys::DeviceScan& d = u.M.Devices;
        const sys::DeviceInfo& driver = d.Devices[sys::kDevCamera];
        g.Section(u.L(L"Cameras", L"カメラ"), 1);
        if (d.CameraConflict())
            (void)g.Banner(u.L(L"EpiCam (ROOT\\EPICAM) is enabled, too. Disable this diagnostic driver in Device Manager: both use the same camera hardware.", L"診断用の EpiCam（ROOT\\EPICAM）も有効です。同じカメラを取り合うため、デバイスマネージャーで無効にしてください。"));
        else if (driver.State == sys::Health::Absent) u.NotConnected(u.L(L"Install the EpiCamAvs driver to use the cameras.", L"EpiCamAvs ドライバーを入れるとカメラを使えます。"));
        for (int i = 0; i < sys::kLenses; ++i) {
            const Rect r = g.Row(46, 6);
            const sys::Health health = d.Lenses[i];
            g.Fill(r, color::Raised, ui::kRadiusControl);
            g.Icon(r.left + 12, r.top + 14, ui::icon::Camera, 2, health == sys::Health::Online ? color::Display : color::Muted);
            const float left = u.Badge(r.right - 10, r.top + 12, u.HealthText(health), Ui::HealthColor(health));
            g.Fit(Rect{r.left + 42, r.top, left - 8, r.bottom}, u.L(sys::kLensIds[i].English, sys::kLensIds[i].Japanese), 13, health == sys::Health::Online ? color::Primary : color::Secondary);
        }
        u.Line(u.L(L"EpiCamAvs driver", L"EpiCamAvs ドライバー"), driver.Version.empty() ? std::wstring(L"\u2013") : driver.Version);
        if (driver.State == sys::Health::Fault) u.Line(u.L(L"Problem code", L"問題コード"), std::to_wstring(driver.Problem), color::SignalText);
        g.EndLines();
        if (g.Button(Gui::Id("opencamera"), g.Row(48), u.L(L"Open Windows Camera", L"Windows カメラを開く"), true)) u.Out.OpenCamera = true;
    }
};

} // namespace app
} // namespace epi
