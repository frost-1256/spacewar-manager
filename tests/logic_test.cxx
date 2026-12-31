// SPDX-License-Identifier: MIT
//
// Everything behind the interface, with simulated drivers. The four interfaces are checked by
// src/ioctl/layout.hxx when this compiles.
#include "check.hxx"
#include "../src/app/view.hxx"
#include "../src/app/workers.hxx"
#include <filesystem>

using namespace epi;
using namespace epi::app;

static void SettingsFile()
{
    Settings a;
    a.Port.LimitOn = true; a.Port.Limit = 85; a.Port.Usb = port::Role::Host; a.Port.Bypass = a.Port.Reverse = true; a.Port.CurrentOn = true; a.Port.CurrentMa = 2500;
    a.Glyph.On = false; a.Glyph.ActiveMode = led::Mode::Music; a.Glyph.Music.BatteryWhenSilent = false; a.Glyph.Raw.Level[3] = 1234; a.Glyph.Seq.Steps.resize(3); a.Glyph.Seq.Steps[2][7] = 4095;
    a.Haptics.Music.On = true; a.Haptics.Touch.Strength = 33; a.Flash.Ma = 200; a.App.Language = 2; a.App.Tray = false; a.Graph.Hours = 6;
    a.Touch.DoubleTapToWake = true; a.Touch.ProximityPocketGuard = false;
    const std::string text = SaveJson(a);
    CHECK(text.find("ypass") == std::string::npos && text.find("everse\": true") == std::string::npos);
    Settings b;
    CHECK(LoadJson(text, &b));
    a.Port.Bypass = a.Port.Reverse = false;
    CHECK(SaveJson(b) == text && b.Port == a.Port && !b.Glyph.On && b.Glyph.Seq.Steps.size() == 3 && b.Glyph.Seq.Steps[2][7] == 4095 && b.App.Language == 2 && b.Touch.DoubleTapToWake && !b.Touch.ProximityPocketGuard);
    // Out of range, wrong types, other programs, damage
    CHECK(LoadJson(R"({"format":"SpacewarManager","flash":{"torchMa":9999},"power":{"charge":{"limit":3,"current":99999}},"app":{"language":7,"tray":"x"},"graph":{"hours":5}})", &b));
    CHECK(b.Flash.Ma == 300 && b.Port.Limit == 50 && b.Port.CurrentMa == 6500 && b.App.Language == 2 && b.Graph.Hours == 6);
    const std::string before = SaveJson(b);
    for (const char* bad : {"", "{", "{ damaged", "[]", R"({"format":"EpiPortStudio"})"}) CHECK(!LoadJson(bad, &b) && SaveJson(b) == before);
    for (size_t i = 0; i + 2 < text.size(); i += 97) { Settings c; CHECK(!LoadJson(text.substr(0, i), &c)); }
    // Presets of EpiGlyph Studio
    led::Settings s;
    CHECK(led::LoadJson(led::SaveJson(a.Glyph, led::Part::Preset), &s, led::Part::Preset) && s.ActiveMode == led::Mode::Music && s.On);
}

// Checked on the phone: which channel is where on its back.
static void GlyphPlaces()
{
    const uint32_t ring[4] = {3, 4, 1, 2}, bar[8] = {7, 14, 13, 9, 11, 8, 10, 12};        // C1 top right .. C4 bottom right; D1_1 bottom .. D1_8 top
    for (uint32_t i = 0; i < 4; ++i) CHECK(glyph::kLampMap[glyph::kLampRing + i].Channel == ring[i]);
    for (uint32_t i = 0; i < 8; ++i) CHECK(glyph::kLampMap[glyph::kLampBar + i].Channel == bar[i]);
    led::Phone phone;
    phone.Place({0, 0, 758, 1592});
    const float middleX = phone.Center(glyph::kLampMap[glyph::kLampDot].Channel).x, middleY = 1592 * 0.494f;
    const auto place = [&](uint32_t c) { const ui::Point p = phone.Center(c); return (p.y < middleY ? 0 : 2) + (p.x < middleX ? 1 : 0); };
    CHECK(place(3) == 0 && place(4) == 1 && place(1) == 3 && place(2) == 2);
    for (uint32_t i = 0; i + 1 < 8; ++i) CHECK(phone.Center(bar[i]).y > phone.Center(bar[i + 1]).y);
    CHECK(phone.Center(15).y > phone.Center(bar[0]).y && phone.Center(bar[7]).y > phone.Center(1).y);
    // A tap finds what is drawn there.
    for (uint32_t c = 0; c < glyph::kChannels; ++c) if ((glyph::kMaskUnused >> c & 1) == 0) CHECK(phone.Hit(phone.Center(c).x, phone.Center(c).y) == static_cast<int>(c));
    // The battery fills from the USB-C port upwards.
    led::Engine engine;
    led::Settings s;
    s.ActiveMode = led::Mode::Battery;
    const led::Levels half = engine.Render(s, 0.1f, {50, false}, {});
    for (uint32_t i = 0; i < 8; ++i) CHECK((half[bar[i]] != 0) == (i < 4));
    s.On = false;
    CHECK(engine.Render(s, 0.1f, {50, false}, {}) == led::Levels{});
}

struct FakeGlyph final : led::IDevice {
    led::Levels Shown = {};
    bool There = true, Direct = false;
    int Sets = 0, Releases = 0;
    bool Open() override { return There; }
    void Close() override {}
    led::DevResult Status(led::DevStatus* s) override { s->Ready = true; s->Direct = Direct; s->Shown = Shown; return There ? led::DevResult::Ok : led::DevResult::Gone; }
    led::DevResult Set(const led::Levels& l) override { Shown = l; Direct = true; ++Sets; return led::DevResult::Ok; }
    led::DevResult Release() override { Direct = false; ++Releases; return led::DevResult::Ok; }
    led::DevResult SetCurrent(int) override { return led::DevResult::Ok; }
    led::DevResult SetScaling(const std::array<uint8_t, led::kChannels>&) override { return led::DevResult::Ok; }
    led::DevResult Currents(led::DevCurrents* c) override { c->Current = 160; return led::DevResult::Ok; }
};
static void GlyphControl()
{
    FakeGlyph device;
    led::Controller c(device);
    led::Settings s;
    led::Snapshot n;
    (void)c.Tick(&s, false, 0.1f, {}, {}, &n);
    CHECK(n.Connected && device.Releases == 1 && device.Sets == 0 && c.Settled());      // dynamic lighting: Windows has the lights
    s.ActiveMode = led::Mode::Manual;
    s.Manual.fill(4095);
    (void)c.Tick(&s, false, 0.1f, {}, {}, &n);
    CHECK(device.Sets == 1 && device.Shown[3] == 4095);
    s.On = false;
    (void)c.Tick(&s, false, 0.1f, {}, {}, &n);
    CHECK(device.Shown == led::Levels{} && device.Direct);                              // off is dark, not the lights of Windows
    s.On = true;
    s.ActiveMode = led::Mode::Passthrough;
    (void)c.Tick(&s, false, 60.0f, {}, {}, &n);
    CHECK(device.Releases == 2);
    device.There = false;
    (void)c.Tick(&s, false, 60.0f, {}, {}, &n);
    CHECK(!n.Connected || !c.Settled());
    device.There = true;
    c.Retry();
    (void)c.Tick(&s, false, 0.0f, {}, {}, &n);
    CHECK(n.Connected);
}

// With a hidden window and nothing switched on, nobody wakes up.
static void Sleeping()
{
    led::Settings g;
    led::Snapshot n;
    CHECK(GlyphWait(g, n, false, Watch::Hidden) == kForever);
    n.Connected = true;
    CHECK(GlyphWait(g, n, true, Watch::Hidden) == kForever && GlyphWait(g, n, false, Watch::Hidden) > 0);
    for (const led::Mode m : {led::Mode::Manual, led::Mode::Raw, led::Mode::Sequence}) { g.ActiveMode = m; CHECK(GlyphWait(g, n, true, Watch::Hidden) == kForever); }
    n.Playing = true;
    CHECK(GlyphWait(g, n, true, Watch::Hidden) > 0.03 && GlyphWait(g, n, true, Watch::Hidden) < 0.04);
    g.ActiveMode = led::Mode::Effect;
    CHECK(GlyphWait(g, n, true, Watch::Hidden) > 0.03 && GlyphWait(g, n, true, Watch::Hidden) < 0.04);
    g.ActiveMode = led::Mode::Music;
    CHECK(GlyphWait(g, n, true, Watch::Hidden) == 1.0 / 40);
    g.On = false;
    CHECK(GlyphWait(g, n, true, Watch::Hidden) == kForever);
    g.On = true;
    g.ActiveMode = led::Mode::Battery;
    n.Power = {60, false};
    CHECK(GlyphWait(g, n, true, Watch::Hidden) == 30);
    n.Power = {60, true};
    CHECK(GlyphWait(g, n, true, Watch::Hidden) > 0.03 && GlyphWait(g, n, true, Watch::Hidden) < 0.04);
    double next = 10.0;
    CHECK(GlyphRest(1.0 / 30, 10.0, 10.05, &next) == kGlyphMinRest && next > 10.05);
    CHECK(GlyphRest(1.0 / 30, 10.0, 10.01, &next) > 0.02);

    port::Snapshot p;
    CHECK(PortWait(p, false, Watch::Hidden) == 60);
    p.Connected = true;
    CHECK(PortWait(p, false, Watch::Hidden) == 30 && PortWait(p, false, Watch::Visible) == 1 && PortWait(p, true, Watch::Hidden) == 0.1);
    p.Now.Reverse = true;
    CHECK(PortWait(p, false, Watch::Hidden) == 1);          // the watch over battery share
    static_assert(PowerPage::kLiveGap > 30, "the curve must not break in the background");

    motor::Settings h;
    motor::Snapshot m;
    CHECK(HapticsWait(h, m, Watch::Hidden) == 60);
    m.Connected = true;
    CHECK(HapticsWait(h, m, Watch::Hidden) == kForever);
    h.Enabled = false; m.Connected = false;
    CHECK(HapticsWait(h, m, Watch::Hidden) == kForever);

    flash::Snapshot f;
    CHECK(FlashWait(f, Watch::Hidden, 0) == kForever);
    f.Connected = true;
    CHECK(FlashWait(f, Watch::Hidden, 0) == kForever);
    f.Status.Mode = EPIFLASH_MODE_TORCH;
    CHECK(FlashWait(f, Watch::Hidden, 0) == 5 && FlashWait(f, Watch::Page, 0) == 1);
}

// One stream, two listeners.
static void SharedAudio()
{
    int hits = 0;
    AudioHub hub([&](const motor::Hit& h) { CHECK(h.From == motor::Source::Music && h.Strength > 0); ++hits; });
    CHECK(!hub.Capturing());
    motor::Settings s;
    s.Music.On = true;
    hub.Configure(s);
    int lights = 0;
    // A kick twice a second over silence. Fed as the capture thread does it.
    const auto play = [&] {
        hits = lights = 0;
        float samples[480];
        bool dark = true;
        for (int block = 0; block < 300; ++block) {
            for (int i = 0; i < 480; ++i) { const float t = static_cast<float>((block * 480 + i) % 24000) / 48000; samples[i] = 0.8f * std::exp(-t * 18) * std::sin(2 * 3.14159265f * 60 * t); }
            hub.Samples(samples, 480, 48000);
            hub.Frame(0.01f);
            const led::AudioFeatures f = hub.Lights.Analyze(led::Settings().Music, 0.01f);
            if (f.Kick > 0.6f && dark) ++lights;
            dark = f.Kick < 0.3f;
        }
    };
    hub.TestListeners(true, true);
    play();
    CHECK(hits >= 5 && hits <= 9 && lights >= 5 && lights <= 8);
    CHECK(hub.Drums().Level >= 0);
    hub.TestListeners(false, true);
    hub.Lights.Clear();
    play();
    CHECK(hits >= 5 && lights == 0);
    hub.TestListeners(true, false);
    play();
    CHECK(hits == 0 && lights >= 5);
    s.Enabled = false;                          // paused: nothing is felt
    hub.Configure(s);
    hub.TestListeners(false, true);
    play();
    CHECK(hits == 0);
}

struct FakeFlash final : flash::IFlash {
    bool There = true;
    DWORD Answer = 0, Retry = 0;
    ULONG Mode = 0;
    int Ma = 0, Offs = 0, Flashes = 0;
    bool Open() override { return There; }
    void Close() override {}
    DWORD Status(EPIFLASH_STATUS* s) override { *s = {}; s->Version = EPIFLASH_VERSION; s->Mode = Mode; s->CurrentMa = static_cast<ULONG>(Ma); s->RetryMs = Retry; return There ? 0ul : ERROR_FILE_NOT_FOUND; }
    DWORD Off() override { ++Offs; Mode = 0; return There ? 0ul : ERROR_FILE_NOT_FOUND; }
    DWORD Torch(int ma) override { if (Answer) return Answer; Ma = ma; Mode = EPIFLASH_MODE_TORCH; return 0; }
    DWORD Flash(int ma, int ms) override { CHECK(ma == 200 && ms == 100); if (Answer) return Answer; ++Flashes; Mode = 0; return 0; }
};
static void Flash()
{
    using flash::Wish;
    for (int ma = -5; ma < 400; ++ma) { const int r = flash::RoundMa(ma); CHECK(r >= 10 && r <= 300 && r % 10 == 0); }
    FakeFlash d;
    flash::Controller c(d);
    Wish on{Wish::Kind::Torch, 123}, off{}, strobe{Wish::Kind::Strobe, 200};
    c.Step(nullptr, 0, 0);
    CHECK(c.State().Connected && !c.State().Lit());
    c.Step(&on, 1, 1);
    CHECK(c.State().Lit() && d.Ma == 120 && c.State().Handled == 1);
    c.Step(&strobe, 2, 2);
    CHECK(d.Flashes == 1 && c.State().RestUntil > 2.4 && !c.State().Lit());
    c.Step(&strobe, 3, 2.2);                    // too soon: not even asked
    CHECK(d.Flashes == 1 && c.State().Error == ERROR_BUSY && c.State().Handled == 3);
    c.Step(&strobe, 4, 3);
    CHECK(d.Flashes == 2);
    d.Answer = ERROR_ACCESS_DENIED;
    c.Step(&on, 5, 4);
    CHECK(c.State().Error == ERROR_ACCESS_DENIED && c.State().Connected && !c.State().Lit());
    d.Answer = ERROR_BUSY; d.Retry = 700;
    c.Step(&on, 6, 5);
    CHECK(c.State().RestUntil == 5.7);
    d.Answer = 0;
    c.Step(&on, 7, 6);
    const int offs = d.Offs;
    c.Finish();
    CHECK(d.Offs == offs + 1);                  // the program ends: its light goes off
    FakeFlash other;                            // a light that somebody else has switched on stays
    other.Mode = EPIFLASH_MODE_TORCH;
    flash::Controller watcher(other);
    watcher.Step(nullptr, 0, 0);
    watcher.Finish();
    CHECK(other.Offs == 0);
    FakeFlash none;
    none.There = false;
    flash::Controller lost(none);
    lost.Step(&on, 1, 0);
    CHECK(!lost.State().Connected && lost.State().Handled == 1 && !lost.State().Lit());
}

struct FakePort final : port::IPort {
    EPIPORT_STATUS S = {};
    int Charges = 0, Reverses = 0;
    port::Dev Answer = port::Dev::Ok;
    FakePort() { S.Version = EPIPORT_VERSION; S.Valid = EPIPORT_VALID_BATTERY; S.SocPct = 60; S.VoltageMv = 4000; }
    bool Open() override { return true; }
    void Close() override {}
    port::Dev Probe(EPIPORT_STATUS* s) override { *s = S; return port::Dev::Ok; }
    port::Dev Status(EPIPORT_STATUS* s) override { *s = S; return port::Dev::Ok; }
    port::Dev Thermal(EPIPORT_THERMAL*) override { return port::Dev::Failed; }
    port::Dev StartUcsi() override { return port::Dev::Ok; }
    port::Dev SetCharge(const EPIPORT_CHARGE& c) override { ++Charges; S.Policy = c; return port::Dev::Ok; }
    port::Dev SetRole(const EPIPORT_ROLE& r) override { S.RoleMode = r.Mode; S.RoleFlags = r.Flags; return port::Dev::Ok; }
    port::Dev SetReverse(bool on) override { ++Reverses; if (Answer == port::Dev::Ok) S.Flags = on ? EPIPORT_FLAG_REVERSE : 0; return Answer; }
};
static void Port()
{
    FakePort d;
    port::Wish saved;
    saved.LimitOn = saved.Bypass = saved.Reverse = true;
    port::Controller c(d, saved, true);
    port::Notifier notes;
    c.Step(0);
    CHECK(d.S.Policy.Mode == EPIPORT_CHARGE_LIMIT && d.S.Policy.LimitPct == 80 && d.Reverses == 0);        // never at the start
    CHECK(notes.Step(c.State()).What == port::Notice::Kind::None);
    port::Wish w = c.State().Now;
    w.Reverse = true;
    c.Want(w, 1, 1);
    CHECK(c.Waiting());
    c.Step(2);
    CHECK(c.State().Now.Reverse && c.State().Handled == 1 && notes.Step(c.State()).What == port::Notice::Kind::ShareOn);
    // The driver ends it because a charger was plugged in.
    d.S.Flags = EPIPORT_FLAG_ONLINE; d.S.ReverseStops = 1; d.S.LastReverseStop = EPIPORT_REVERSE_USB;
    c.Step(3);
    const port::Notice n = notes.Step(c.State());
    CHECK(!c.State().Now.Reverse && n.What == port::Notice::Kind::ShareStopped && n.Reason == EPIPORT_REVERSE_USB && port::NoticeText(n, false).find(L"USB") != std::wstring::npos);
    d.Answer = port::Dev::Charging;
    c.Want(w, 2, 4);
    c.Step(5);
    CHECK(!c.State().Now.Reverse && c.State().Last == port::Trouble::Reverse && c.State().Why == port::Dev::Charging);
    CHECK(port::PortDevice::Of(ERROR_BAD_COMMAND) == port::Dev::Charging && port::PortDevice::Of(ERROR_BAD_LENGTH) == port::Dev::Failed && port::PortDevice::Of(ERROR_INVALID_HANDLE) == port::Dev::Gone);
    d.S.Version = 6;                            // another version of the driver is not touched
    port::Controller old(d, saved, true);
    const int charges = d.Charges;
    old.Step(0);
    CHECK(!old.State().Connected && old.State().OldDriver && d.Charges == charges);
}

static void System()
{
    CHECK(sys::HasId(L"ROOT\\EPICAM\0", sys::kIds[sys::kDevCameraDiag]) && !sys::HasId(L"ROOT\\EPICAMAVS\0", sys::kIds[sys::kDevCameraDiag]) && sys::HasId(L"x\0root\\epicamavs\0", sys::kIds[sys::kDevCamera]));
    CHECK(sys::HasId(L"ACPI\\AKAT0003\0", sys::kIds[sys::kDevGlyph]) && !sys::HasId(L"\0", sys::kIds[sys::kDevPort]));
    CHECK(sys::HasId(L"ROOT\\SPACEWARFPWBDI\0", sys::kIds[sys::kDevFingerprint]) && sys::HasId(L"ROOT\\EPII2C\0", sys::kIds[sys::kDevQupI2c]));
    for (const int id : {sys::kDevQupI2cSpb, sys::kDevQupUart, sys::kDevQupGpi, sys::kDevQupSpi}) {
        CHECK(!sys::HasId(L"ACPI\\QCOM0A10\0", sys::kIds[id]) && !sys::IsId(L"ACPI\\QCOM0A10\\2", sys::kIds[id]) && sys::kIds[id].Service != nullptr);
    }
    CHECK(sys::HealthOf(false, 0, 0) == sys::Health::Absent && sys::HealthOf(true, DN_STARTED, 0) == sys::Health::Online && sys::HealthOf(true, DN_HAS_PROBLEM, CM_PROB_DISABLED) == sys::Health::Disabled && sys::HealthOf(true, DN_HAS_PROBLEM, 10) == sys::Health::Fault);
    // Multi-instance merge order (e.g. EpiI2cSpb with Online + Disabled buses): Online always wins, Fault beats Disabled, Absent never replaces.
    CHECK(sys::BetterHealth(sys::Health::Disabled, sys::Health::Online) && !sys::BetterHealth(sys::Health::Online, sys::Health::Disabled));
    CHECK(sys::BetterHealth(sys::Health::Fault, sys::Health::Online) && !sys::BetterHealth(sys::Health::Online, sys::Health::Fault));
    CHECK(sys::BetterHealth(sys::Health::Disabled, sys::Health::Fault) && !sys::BetterHealth(sys::Health::Fault, sys::Health::Disabled));
    CHECK(sys::BetterHealth(sys::Health::Absent, sys::Health::Disabled) && !sys::BetterHealth(sys::Health::Disabled, sys::Health::Absent));
    CHECK(!sys::BetterHealth(sys::Health::Online, sys::Health::Online) && !sys::BetterHealth(sys::Health::Online, sys::Health::Absent));
    CHECK(sys::RateFor({59, 60, 119}, 60) == 60 && sys::RateFor({59}, 60) == 59 && sys::RateFor({59, 60, 119}, 120) == 119 && sys::RateFor({60}, 90) == 0 && sys::RateFor({}, 60) == 0);
    const sys::DeviceScan here = sys::ScanDevices();                                    // a PC: runs through, finds no phone
    CHECK(!here.CameraConflict());
    ui::DeviceLink link(L"\\\\.\\NoSuchDevice");
    CHECK(!link.Open() && !link.Refused() && link.Call(1) == ERROR_INVALID_HANDLE);

    // Autostart in a registry file of its own
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / (L"manager_test_" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    const std::wstring hive = (folder / L"test.hive").wstring();
    {
        const ui::Autostart a(L"C:\\x\\SpacewarManager.exe", hive);
        CHECK(!a.Enabled() && a.Legacy() == 0 && a.Set(true) == 0 && a.Enabled() && a.RemoveLegacy() == 0 && a.Enabled());
        HKEY key = nullptr;
        CHECK(RegLoadAppKeyW(hive.c_str(), &key, KEY_ALL_ACCESS, 0, 0) == 0);
        for (const wchar_t* name : {L"EpiPortStudio", L"EpiHapticsStudio", L"SomethingElse"}) CHECK(RegSetKeyValueW(key, ui::kRunKey, name, REG_SZ, L"x", 4) == 0);
        RegCloseKey(key);
        CHECK(a.Legacy() == 5 && a.RemoveLegacy() == 0 && a.Legacy() == 0 && a.Enabled());
        CHECK(RegLoadAppKeyW(hive.c_str(), &key, KEY_ALL_ACCESS, 0, 0) == 0);
        CHECK(RegGetValueW(key, ui::kRunKey, L"SomethingElse", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == 0);     // only the three
        RegCloseKey(key);
        CHECK(a.Set(false) == 0 && !a.Enabled());
    }
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
}

// A phone with everything in order
static Model Healthy()
{
    Model m;
    m.Scanned = true;
    for (int i = 0; i < sys::kDevices; ++i) if (i != sys::kDevCameraDiag) { m.Devices.Devices[i].State = sys::Health::Online; m.Devices.Devices[i].Version = L"1.0.0.7"; m.Devices.Devices[i].Instance = L"ROOT\\SECRET\\0000"; }
    m.Devices.Devices[sys::kDevPmic].Service = L"EpiPmicGlink";
    for (sys::Health& h : m.Devices.Lenses) h = sys::Health::Online;
    m.Port.Connected = m.Glyph.Connected = m.Glyph.Status.Ready = m.Haptics.Connected = m.Flash.Connected = true;
    m.Port.Status.Valid = EPIPORT_VALID_TEMP; m.Port.Status.TempDeciC = 300; m.Port.Status.Flags = EPIPORT_FLAG_EPIPMIC;
    m.Port.Thermal.Valid = 1; m.Port.Thermal.HottestDeciC = 500;
    m.Platform.Known = true; m.Platform.At = 1798423456; m.Platform.TestSigning = true; m.Platform.DwmMb = 200; m.Platform.AutoGuard = 0; m.Platform.SleepStudyDisabled = 1;
    m.Platform.HibernateEnabled = 0; m.Platform.SlateMode = 0; m.Platform.Qci2cStart = 4; m.Platform.UptimeSeconds = 5000; m.Platform.Windows = L"10.0.26100.1";
    m.Platform.WbioSrvcState = SERVICE_RUNNING; m.Platform.FodOverlayState = SERVICE_RUNNING; m.Platform.FpEngineAdapter = true; m.Platform.QcTreeFsListener = 0;
    m.Ufs.Known = true; m.Ufs.DisableDeleteNotify = 1; m.Ufs.HiberbootEnabled = 0; m.Ufs.LowerFilterPresent = true; m.Ufs.ServiceStart = 0;
    m.Ufs.LiveStatsOk = true; m.Ufs.ActiveFilterCount = 6; m.Ufs.UfsDisksSeen = 6; m.Ufs.UfsUnresolvedSeen = 0; m.Ufs.ProtectedLunMask = 0x3E;
    m.Ufs.HealthOk = true; m.Ufs.FlagsOk = true; m.Ufs.PreEolInfo = uint8_t{0x01}; m.Ufs.LifeTimeEstA = uint8_t{0x02}; m.Ufs.LifeTimeEstB = uint8_t{0x02}; m.Ufs.PermanentWpEn = uint8_t{0}; m.Ufs.PowerOnWpEn = uint8_t{1}; m.Ufs.BackgroundOpsEn = uint8_t{1};
    m.Cellular.Known = true; m.Cellular.Present = true; m.Cellular.SlotCount = 2; m.Cellular.CurrentSlot = 0; m.Cellular.ProviderName = L"SECRET_CARRIER"; m.Cellular.ProviderId = L"99999";
    m.AudioText = L"SECRET speaker"; m.Message = L"SECRET file"; m.Display.Device = L"SECRET";
    return m;
}
static void Diagnosis()
{
    const auto run = [](const Model& m) { return Doctor(m, false).Run(); };
    const auto item = [&](const Model& m, int id) { const HealthReport r = run(m); for (const HealthItem& i : r.Drivers) if (i.Id == id) return i; CHECK(false); return HealthItem{}; };
    const auto check = [&](const Model& m, Check c) { return run(m).Checks[static_cast<size_t>(c)]; };
    const Model good = Healthy();
    HealthReport r = run(good);
    CHECK(r.Drivers.size() == sys::kDevices && r.Driver.Ok == 23 && r.Driver.Total() == 23 && r.System.Ok == 12 && r.Ok() == r.Total() && r.Worst() == Grade::Ok);
    CHECK(item(good, sys::kDevCameraDiag).Is == Grade::Skipped);
    CHECK(run(Model{}).Worst() == Grade::Unknown && run(Model{}).Total() == 0);     // before the first scan nothing is said
    for (const int id : {sys::kDevFingerprint, sys::kDevQupI2c, sys::kDevQupI2cSpb, sys::kDevQupUart, sys::kDevQupGpi, sys::kDevQupSpi, sys::kDevIpa, sys::kDevMbb, sys::kDevRmtfsMem}) CHECK(!Doctor::Core(id));
    CHECK(Doctor::Core(sys::kDevTouch));

    // Each trouble on its own: what it does to its line, and that it does nothing else.
    const auto driver = [&](int id, Grade grade, const wchar_t* text, auto change) {
        Model m = good;
        change(m);
        const HealthItem i = item(m, id);
        const HealthReport all = run(m);
        CHECK(i.Is == grade && i.Note.find(text) != std::wstring::npos);
        CHECK(all.Warn() + all.Error() == (grade > Grade::Ok ? 1 : 0));
    };
    driver(sys::kDevTouch, Grade::Error, L"Code 10", [](Model& m) { m.Devices.Devices[sys::kDevTouch].State = sys::Health::Fault; m.Devices.Devices[sys::kDevTouch].Problem = 10; });
    driver(sys::kDevWifi, Grade::Error, L"not find", [](Model& m) { m.Devices.Devices[sys::kDevWifi] = {}; });
    driver(sys::kDevAudio, Grade::Warn, L"not installed", [](Model& m) { m.Devices.Devices[sys::kDevAudio] = {}; });
    driver(sys::kDevAdsp, Grade::Warn, L"disabled", [](Model& m) { m.Devices.Devices[sys::kDevAdsp].State = sys::Health::Disabled; m.Devices.Devices[sys::kDevAdsp].Problem = CM_PROB_DISABLED; });
    driver(sys::kDevPort, Grade::Warn, L"1.0.0.7 is needed", [](Model& m) { m.Devices.Devices[sys::kDevPort].Version = L"1.0.0.6"; });
    driver(sys::kDevPort, Grade::Ok, L"0 errors", [](Model& m) { m.Devices.Devices[sys::kDevPort].Version = L"1.0.0.10"; });
    driver(sys::kDevPort, Grade::Warn, L"2 errors", [](Model& m) { m.Port.Status.FailedRequests = 2; });
    driver(sys::kDevPort, Grade::Error, L"does not answer", [](Model& m) { m.Port.Connected = false; });
    driver(sys::kDevPmic, Grade::Skipped, L"qcpmicglink", [](Model& m) { m.Devices.Devices[sys::kDevPmic].Service = L"qcpmicglink"; });
    driver(sys::kDevGlyph, Grade::Warn, L"errors 3", [](Model& m) { m.Glyph.Diagnostics = led::DevDiagnostics{1, 0, 2, 0, 0, false}; });
    driver(sys::kDevGlyph, Grade::Error, L"pins", [](Model& m) { m.Glyph.Diagnostics = led::DevDiagnostics{0, 0, 0, 0, 0, true}; });
    driver(sys::kDevGlyph, Grade::Error, L"chip", [](Model& m) { m.Glyph.Status.Ready = false; });
    driver(sys::kDevHaptics, Grade::Warn, L"errors 5", [](Model& m) { m.Haptics.Status.BusErrors = 5; });
    driver(sys::kDevHaptics, Grade::Error, L"BLOCKED", [](Model& m) { m.Haptics.Status.Blocked = EPIHAP_BLOCK_OWNER; });
    driver(sys::kDevFlash, Grade::Warn, L"too hot", [](Model& m) { m.Flash.Status.LastFault = 0x1000; });
    driver(sys::kDevFlash, Grade::Error, L"BLOCKED", [](Model& m) { m.Flash.Status.Blocked = EPIFLASH_BLOCK_ID; });
    driver(sys::kDevCamera, Grade::Warn, L"2 of 3", [](Model& m) { m.Devices.Lenses[1] = sys::Health::Absent; });
    driver(sys::kDevCameraDiag, Grade::Error, L"EpiCamAvs", [](Model& m) { m.Devices.Devices[sys::kDevCameraDiag].State = sys::Health::Online; });
    driver(sys::kDevCameraDiag, Grade::Skipped, L"disabled", [](Model& m) { m.Devices.Devices[sys::kDevCameraDiag].State = sys::Health::Disabled; m.Devices.Devices[sys::kDevCameraDiag].Problem = CM_PROB_DISABLED; });

    // Fingerprint (SpacewarFpWbdi): optional when absent, version & service & adapter & QcTrEE checks when online
    driver(sys::kDevFingerprint, Grade::Skipped, L"not installed (optional)", [](Model& m) { m.Devices.Devices[sys::kDevFingerprint] = {}; });
    driver(sys::kDevFingerprint, Grade::Skipped, L"disabled", [](Model& m) { m.Devices.Devices[sys::kDevFingerprint].State = sys::Health::Disabled; m.Devices.Devices[sys::kDevFingerprint].Problem = CM_PROB_DISABLED; });
    driver(sys::kDevFingerprint, Grade::Error, L"Code 10", [](Model& m) { m.Devices.Devices[sys::kDevFingerprint].State = sys::Health::Fault; m.Devices.Devices[sys::kDevFingerprint].Problem = 10; });
    driver(sys::kDevFingerprint, Grade::Ok, L"Windows Hello & FOD overlay running", [](Model& m) { m.Devices.Devices[sys::kDevFingerprint].Version = L"1.0.0.3"; });
    driver(sys::kDevFingerprint, Grade::Ok, L"Windows Hello & FOD overlay running", [](Model& m) { m.Devices.Devices[sys::kDevFingerprint].Version = L"1.0.0.3"; m.Platform.QcTreeFsListener.reset(); });
    driver(sys::kDevFingerprint, Grade::Warn, L"too old, 1.0.0.3 is needed", [](Model& m) { m.Devices.Devices[sys::kDevFingerprint].Version = L"1.0.0.2"; });
    driver(sys::kDevFingerprint, Grade::Error, L"SpacewarEngineAdapter.dll missing", [](Model& m) { m.Platform.FpEngineAdapter = false; });
    driver(sys::kDevFingerprint, Grade::Warn, L"WbioSrvc is not running", [](Model& m) { m.Platform.WbioSrvcState = SERVICE_STOPPED; });
    driver(sys::kDevFingerprint, Grade::Warn, L"WbioSrvc is not running", [](Model& m) { m.Platform.WbioSrvcState.reset(); });
    driver(sys::kDevFingerprint, Grade::Warn, L"FOD overlay service is not running", [](Model& m) { m.Platform.FodOverlayState = SERVICE_STOPPED; });
    driver(sys::kDevFingerprint, Grade::Warn, L"FOD overlay service is not running", [](Model& m) { m.Platform.FodOverlayState.reset(); });
    driver(sys::kDevFingerprint, Grade::Warn, L"QcTrEE FSListener should be 0", [](Model& m) { m.Platform.QcTreeFsListener = 1; });
    {
        const auto fpJa = [](const Model& model) {
            for (const HealthItem& i : Doctor(model, true).Run().Drivers) if (i.Id == sys::kDevFingerprint) return i;
            CHECK(false);
            return HealthItem{};
        };
        Model f = good;
        CHECK(fpJa(f).Is == Grade::Ok && fpJa(f).Note == L"Windows Hello・FOD オーバーレイ動作中");
        f.Devices.Devices[sys::kDevFingerprint] = {};
        CHECK(fpJa(f).Is == Grade::Skipped && fpJa(f).Note == L"未導入（任意）");
        f = good; f.Devices.Devices[sys::kDevFingerprint].Version = L"1.0.0.2";
        CHECK(fpJa(f).Is == Grade::Warn && fpJa(f).Note == L"古いバージョンです（1.0.0.3 が必要）");
        f = good; f.Platform.FpEngineAdapter = false;
        CHECK(fpJa(f).Is == Grade::Error && fpJa(f).Note == L"SpacewarEngineAdapter.dll が見つかりません");
        f = good; f.Platform.WbioSrvcState = SERVICE_STOPPED;
        CHECK(fpJa(f).Is == Grade::Warn && fpJa(f).Note == L"WbioSrvc が停止しています");
        f = good; f.Platform.FodOverlayState = SERVICE_STOPPED;
        CHECK(fpJa(f).Is == Grade::Warn && fpJa(f).Note == L"FOD オーバーレイが停止しています");
        f = good; f.Platform.QcTreeFsListener = 1;
        CHECK(fpJa(f).Is == Grade::Warn && fpJa(f).Note == L"QcTrEE FSListener は 0 が推奨です");
        f = good; f.Platform.Known = false;
        CHECK(item(f, sys::kDevFingerprint).Is == Grade::Ok && item(f, sys::kDevFingerprint).Note == L"running");
    }

    // OSS QUPv3 + cellular drivers: optional when absent/disabled, Ok when online, Error on fault
    for (const int id : {sys::kDevQupI2c, sys::kDevQupI2cSpb, sys::kDevQupUart, sys::kDevQupGpi, sys::kDevQupSpi, sys::kDevIpa, sys::kDevMbb, sys::kDevRmtfsMem}) {
        driver(id, Grade::Skipped, L"not installed (optional)", [id](Model& m) { m.Devices.Devices[id] = {}; });
        driver(id, Grade::Skipped, L"disabled", [id](Model& m) { m.Devices.Devices[id].State = sys::Health::Disabled; m.Devices.Devices[id].Problem = CM_PROB_DISABLED; });
        driver(id, Grade::Error, L"Code 10", [id](Model& m) { m.Devices.Devices[id].State = sys::Health::Fault; m.Devices.Devices[id].Problem = 10; });
        driver(id, Grade::Ok, L"running", [](Model&) {});
        Model q = good;
        q.Devices.Devices[id] = {};
        const HealthReport qr = Doctor(q, true).Run();
        for (const HealthItem& i : qr.Drivers) if (i.Id == id) CHECK(i.Is == Grade::Skipped && i.Note == L"未導入（任意）");
    }

    Model m = good;
    m.Platform.AutoGuard = 1;
    r = run(m);
    CHECK(item(m, sys::kDevSensorRpc).Is == Grade::Warn && check(m, Check::AutoGuard).Is == Grade::Warn && r.Warn() == 2 && r.Ok() == r.Total() - 2 && r.Worst() == Grade::Warn);
    CHECK(check(m, Check::AutoGuard).Note.find(L"skipped") != std::wstring::npos);
    CHECK(ShowSensorGuardAction(m.Platform) && !SensorGuardRunningBootGuard(m.Platform) && CanResetSensorGuard(m.Platform, true) && CanResetSensorGuard(m.Platform, false));
    m.Platform.UptimeSeconds = 60;
    CHECK(check(m, Check::AutoGuard).Note.find(L"normal") != std::wstring::npos);
    // When SensorRpcState is unknown (non-elevated), never lock out the UAC button during early boot.
    CHECK(ShowSensorGuardAction(m.Platform) && !SensorGuardRunningBootGuard(m.Platform) && CanResetSensorGuard(m.Platform, true) && CanResetSensorGuard(m.Platform, false));
    m.Platform.AutoGuard.reset();
    CHECK(check(m, Check::AutoGuard).Is == Grade::Skipped);
    CHECK(!ShowSensorGuardAction(m.Platform) && !CanResetSensorGuard(m.Platform, true) && !CanResetSensorGuard(m.Platform, false));

    // Live \\.\EpiSensorRpc states override the uptime heuristic.
    m = good;
    m.Platform.AutoGuard = 1;
    m.Platform.UptimeSeconds = 20;
    m.Platform.SensorRpcState = EpiRpcAutoBlocked;
    CHECK(ShowSensorGuardAction(m.Platform) && !SensorGuardRunningBootGuard(m.Platform) && CanResetSensorGuard(m.Platform, true) && CanResetSensorGuard(m.Platform, false));
    CHECK(item(m, sys::kDevSensorRpc).Is == Grade::Warn && check(m, Check::AutoGuard).Is == Grade::Warn);
    CHECK(check(m, Check::AutoGuard).Note.find(L"AutoBlocked") != std::wstring::npos);

    for (const DWORD stopped : {static_cast<DWORD>(EpiRpcStopped), static_cast<DWORD>(EpiRpcNoFiles), static_cast<DWORD>(EpiRpcSmmuRefused),
                                static_cast<DWORD>(EpiRpcNoChannel), static_cast<DWORD>(EpiRpcNoMemory), static_cast<DWORD>(EpiRpcGaveUp), static_cast<DWORD>(EpiRpcBusy)}) {
        m = good;
        m.Platform.AutoGuard = 0;
        m.Platform.UptimeSeconds = 15;
        m.Platform.SensorRpcState = stopped;
        CHECK(ShowSensorGuardAction(m.Platform) && !SensorGuardRunningBootGuard(m.Platform) && CanResetSensorGuard(m.Platform, true) && CanResetSensorGuard(m.Platform, false));
        CHECK(item(m, sys::kDevSensorRpc).Is == Grade::Warn && check(m, Check::AutoGuard).Is == Grade::Warn);
        for (const bool japanese : {false, true}) {
            const std::wstring rep = ReportText(m, japanese);
            for (const wchar_t* part : {L"SECRET", L"\\", L"ROOT", L"ACPI", L"@"}) CHECK(rep.find(part) == std::wstring::npos);
        }
    }

    for (const DWORD active : {static_cast<DWORD>(EpiRpcWaitingFiles), static_cast<DWORD>(EpiRpcWaitingChannel), static_cast<DWORD>(EpiRpcAttaching),
                               static_cast<DWORD>(EpiRpcListening), static_cast<DWORD>(EpiRpcRetrying)}) {
        m = good;
        m.Platform.AutoGuard = 1;
        m.Platform.UptimeSeconds = 30;
        m.Platform.SensorRpcState = active;
        CHECK(ShowSensorGuardAction(m.Platform) && SensorGuardRunningBootGuard(m.Platform) && !CanResetSensorGuard(m.Platform, true) && !CanResetSensorGuard(m.Platform, false));
        CHECK(item(m, sys::kDevSensorRpc).Is == Grade::Warn && check(m, Check::AutoGuard).Is == Grade::Warn);
        m.Platform.UptimeSeconds = kGuardSeconds;
        CHECK(!SensorGuardRunningBootGuard(m.Platform) && CanResetSensorGuard(m.Platform, true) && CanResetSensorGuard(m.Platform, false));
    }

    // Elevated helper exit code round-tripping
    {
        const sys::GuardOutcome ok = sys::DecodeGuardExitCode(sys::EncodeGuardExitCode({sys::GuardActionResult::Ok, ERROR_SUCCESS}));
        CHECK(ok.Result == sys::GuardActionResult::Ok && ok.Error == ERROR_SUCCESS);
        for (const auto& [res, err] : std::initializer_list<std::pair<sys::GuardActionResult, DWORD>>{
                 {sys::GuardActionResult::RegistryFailed, ERROR_ACCESS_DENIED},
                 {sys::GuardActionResult::OpenFailed, ERROR_FILE_NOT_FOUND},
                 {sys::GuardActionResult::StartFailed, ERROR_GEN_FAILURE}}) {
            const DWORD code = sys::EncodeGuardExitCode({res, err});
            CHECK(code != 0 && code != STILL_ACTIVE);
            const sys::GuardOutcome decoded = sys::DecodeGuardExitCode(code);
            CHECK(decoded.Result == res && decoded.Error == err);
        }
        const sys::GuardOutcome crash = sys::DecodeGuardExitCode(0xC0000005u);
        CHECK(crash.Result == sys::GuardActionResult::ElevationFailed && crash.Error == 0xC0000005u);
        const sys::GuardOutcome still = sys::DecodeGuardExitCode(STILL_ACTIVE);
        CHECK(still.Result == sys::GuardActionResult::ElevationFailed && still.Error == STILL_ACTIVE);
    }

    m = good;
    m.Platform.AutoGuard = 0;
    m.Platform.SensorRpcState = EpiRpcListening;
    CHECK(!ShowSensorGuardAction(m.Platform) && !CanResetSensorGuard(m.Platform, true));
    CHECK(item(m, sys::kDevSensorRpc).Is == Grade::Ok && check(m, Check::AutoGuard).Is == Grade::Ok);
    CHECK(item(m, sys::kDevSensorRpc).Note.find(L"listening") != std::wstring::npos);

    for (const auto& [mb, grade] : std::initializer_list<std::pair<int, Grade>>{{-1, Grade::Skipped}, {299, Grade::Ok}, {300, Grade::Warn}, {450, Grade::Warn}, {451, Grade::Error}}) { m = good; m.Platform.DwmMb = mb; CHECK(check(m, Check::Dwm).Is == grade); }
    for (const auto& [heat, grade] : std::initializer_list<std::pair<LONG, Grade>>{{750, Grade::Ok}, {751, Grade::Warn}, {850, Grade::Warn}, {851, Grade::Error}}) { m = good; m.Port.Thermal.HottestDeciC = heat; CHECK(check(m, Check::SocHeat).Is == grade); }
    for (const auto& [heat, grade] : std::initializer_list<std::pair<LONG, Grade>>{{400, Grade::Ok}, {401, Grade::Warn}, {451, Grade::Error}}) { m = good; m.Port.Status.TempDeciC = heat; CHECK(check(m, Check::BatteryHeat).Is == grade); }
    m = good;
    m.Port = {};
    CHECK(check(m, Check::SocHeat).Is == Grade::Skipped && check(m, Check::BatteryHeat).Is == Grade::Skipped);
    // As in spacewar-doctor.ps1 (with qci2c absent accepted as OK when replaced by OSS QUP)
    m = good;
    m.Platform.TestSigning = false; m.Platform.SleepStudyDisabled = 0; m.Platform.HibernateEnabled = 1; m.Platform.SlateMode = 1; m.Platform.Qci2cStart = 3;
    CHECK(check(m, Check::TestSigning).Is == Grade::Error && check(m, Check::SleepStudy).Is == Grade::Error && check(m, Check::Hibernate).Is == Grade::Warn && check(m, Check::SlateMode).Is == Grade::Warn && check(m, Check::Qci2c).Is == Grade::Error);
    CHECK(run(m).Worst() == Grade::Error && run(m).Error() == 3 && run(m).Warn() == 2);
    m.Platform.SleepStudyDisabled.reset(); m.Platform.HibernateEnabled.reset(); m.Platform.SlateMode.reset(); m.Platform.Qci2cStart.reset(); m.Platform.TestSigning.reset();
    CHECK(check(m, Check::SleepStudy).Is == Grade::Error && check(m, Check::Hibernate).Is == Grade::Warn && check(m, Check::SlateMode).Is == Grade::Warn && check(m, Check::Qci2c).Is == Grade::Ok && check(m, Check::TestSigning).Is == Grade::Warn);

    // Check::Qci2c all 3 states (absent -> Ok, Start=4 -> Ok, Start!=4 -> Error) in EN & JA
    {
        const auto qci2c = [](const Model& model, bool ja) { return Doctor(model, ja).Run().Checks[static_cast<size_t>(Check::Qci2c)]; };
        m = good;
        m.Platform.Qci2cStart.reset();
        CHECK(qci2c(m, false).Is == Grade::Ok && qci2c(m, false).Note == L"absent (OSS QUP)");
        CHECK(qci2c(m, true).Is == Grade::Ok && qci2c(m, true).Note == L"未導入 / 削除済み（OSS QUP）");
        CHECK(Doctor(m, false).Run().Worst() == Grade::Ok && Doctor(m, false).Run().Ok() == Doctor(m, false).Run().Total());
        CHECK(ReportText(m, false).find(L"- [OK] qci2c start type: absent (OSS QUP)\r\n") != std::wstring::npos);
        CHECK(ReportText(m, true).find(L"- [OK] qci2c の起動設定: 未導入 / 削除済み（OSS QUP）\r\n") != std::wstring::npos);
        m.Platform.Qci2cStart = 4;
        CHECK(qci2c(m, false).Is == Grade::Ok && qci2c(m, false).Note == L"4");
        CHECK(qci2c(m, true).Is == Grade::Ok && qci2c(m, true).Note == L"4");
        for (const DWORD bad : {0ul, 1ul, 2ul, 3ul}) {
            m.Platform.Qci2cStart = bad;
            CHECK(qci2c(m, false).Is == Grade::Error && qci2c(m, false).Note.find(L"should be 4") != std::wstring::npos);
            CHECK(qci2c(m, true).Is == Grade::Error && qci2c(m, true).Note.find(L"推奨 4") != std::wstring::npos);
        }
        m.Platform.Known = false;
        m.Platform.Qci2cStart.reset();
        CHECK(qci2c(m, false).Is == Grade::Unknown);
    }

    CHECK(VersionNumber(L"1.0.0.6") < VersionNumber(L"1.0.0.7") && VersionNumber(L"1.0.0.7") < VersionNumber(L"1.0.0.10") && VersionNumber(L"") == 0 && VersionNumber(L"1.0") == 0 && VersionNumber(L"a.b.c.d") == 0);

    // The report: everything that is on the page, and nothing about whose phone it is.
    m = good;
    m.Platform.AutoGuard = 1;
    m.Devices.Devices[sys::kDevTouch].State = sys::Health::Fault;
    m.Devices.Devices[sys::kDevTouch].Problem = 10;
    for (const bool japanese : {false, true}) {
        const std::wstring text = ReportText(m, japanese);
        CHECK(text.rfind(std::wstring(L"# Spacewar Manager ") + kVersion, 0) == 0);
        for (const wchar_t* part : {L"32 / 35 OK, 2 WARN, 1 ERR", L"- [ERR] Touch FT3680 1.0.0.7: ", L"- [WARN] EpiSensorRpc AutoGuard: 1", L"- [--] EpiCam: ", L"- [OK] EpiPort 1.0.0.7: ", L"- [OK] SpacewarFpWbdi 1.0.0.7: ", L"- [OK] EpiIpa 1.0.0.7: ", L"- [OK] EpiMbb 1.0.0.7: ", L"- [OK] EpiRmtfsMem 1.0.0.7: ", L"- [OK] EpiUfsGuard: ", L"- [OK] DisableDeleteNotify: 1\r\n", L"- [OK] HiberbootEnabled: 0\r\n", L"Windows: 10.0.26100.1\r\n", L"- [OK] SleepStudyDisabled: 1\r\n"}) CHECK(text.find(part) != std::wstring::npos);
        for (const wchar_t* part : {L"SECRET", L"99999", L"\\", L"ROOT", L"ACPI", L"@"}) CHECK(text.find(part) == std::wstring::npos);
        for (size_t i = 0; i < text.size(); ++i) CHECK(text[i] != L'\n' || (i > 0 && text[i - 1] == L'\r'));
        CHECK(std::count(text.begin(), text.end(), L'[') == static_cast<ptrdiff_t>(sys::kDevices) + static_cast<ptrdiff_t>(Check::Count));
    }

    // UFS Guard & health grading
    {
        m = good;
        m.Ufs.LowerFilterPresent = false;
        CHECK(check(m, Check::UfsGuard).Is == Grade::Warn && check(m, Check::UfsGuard).Note.find(L"not installed") != std::wstring::npos);
        m = good;
        m.Ufs.ServiceStart = 3;
        CHECK(check(m, Check::UfsGuard).Is == Grade::Warn && check(m, Check::UfsGuard).Note.find(L"Boot-Start") != std::wstring::npos);
        m = good;
        m.Ufs.LiveStatsOk = false; m.Ufs.LiveNeedsAdmin = true; m.Ufs.HealthOk = false; m.Ufs.FlagsOk = false;
        CHECK(check(m, Check::UfsGuard).Is == Grade::Ok && check(m, Check::UfsGuard).Note.find(L"admin") != std::wstring::npos);
        m = good;
        m.Ufs.ProtectedLunMask = 0x02;
        CHECK(check(m, Check::UfsGuard).Is == Grade::Warn);
        m = good;
        m.Ufs.PowerOnWpEn = uint8_t{0};
        CHECK(check(m, Check::UfsGuard).Is == Grade::Warn && check(m, Check::UfsGuard).Note.find(L"HW WP OFF") != std::wstring::npos);
        m = good;
        m.Ufs.PermanentWpEn = uint8_t{1};
        CHECK(check(m, Check::UfsGuard).Is == Grade::Warn && check(m, Check::UfsGuard).Note.find(L"PermWP=1") != std::wstring::npos);
        m = good;
        m.Ufs.PreEolInfo = uint8_t{0x01};
        CHECK(check(m, Check::UfsGuard).Is == Grade::Ok && check(m, Check::UfsGuard).Note.find(L"Normal") != std::wstring::npos);
        m.Ufs.PreEolInfo = uint8_t{0x02};
        CHECK(check(m, Check::UfsGuard).Is == Grade::Warn && check(m, Check::UfsGuard).Note.find(L"Warning") != std::wstring::npos);
        m.Ufs.PreEolInfo = uint8_t{0x03};
        CHECK(check(m, Check::UfsGuard).Is == Grade::Error && check(m, Check::UfsGuard).Note.find(L"Critical") != std::wstring::npos);

        m = good;
        m.Ufs.DisableDeleteNotify = 0;
        CHECK(check(m, Check::DisableDeleteNotify).Is == Grade::Warn);
        m.Ufs.DisableDeleteNotify.reset();
        CHECK(check(m, Check::DisableDeleteNotify).Is == Grade::Warn);
        m = good;
        m.Ufs.HiberbootEnabled = 1;
        CHECK(check(m, Check::HiberbootEnabled).Is == Grade::Warn);
        m.Ufs.HiberbootEnabled.reset();
        CHECK(check(m, Check::HiberbootEnabled).Is == Grade::Warn);
    }

    // The real questions to Windows, on this PC
    const sys::PlatformInfo here = sys::ReadPlatform(5);
    CHECK(here.Known && here.At == 5 && here.TestSigning.has_value() && here.DwmMb > 0 && here.UptimeSeconds > 0 && here.Windows.rfind(L"10.0.", 0) == 0);
    CHECK(here.FpEngineAdapter.has_value());
    CHECK(!sys::ReadServiceState(L"SpacewarNoSuchService_Test").has_value());
    CHECK(sys::ReadServiceState(L"RpcSs").value_or(0) == SERVICE_RUNNING);
    wchar_t sysDir[MAX_PATH] = {};
    const UINT sysLen = GetSystemDirectoryW(sysDir, static_cast<UINT>(std::size(sysDir)));
    CHECK(sysLen > 0 && sys::FileExists(std::wstring(sysDir, sysLen) + L"\\kernel32.dll") && !sys::FileExists(std::wstring(sysDir, sysLen) + L"\\SpacewarNoSuchFile_Test.dll"));
    CHECK(!sys::ReadNumber(L"SYSTEM\\CurrentControlSet\\Services\\SpacewarNoSuchService_Test", L"Start").has_value());
    CHECK(sys::ReadNumber(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR").has_value());
    CHECK(sys::HasId(L"ACPI\\VEN_AKAT&DEV_0001&SUBSYS_IDP07325&REV_0118\0", sys::kIds[sys::kDevGpu]) && sys::HasId(L"WPSS\\VEN_QCOM&DEV_0A28&X\0", sys::kIds[sys::kDevWifi]) && !sys::HasId(L"ACPI\\QCOM0A1BX\0", sys::kIds[sys::kDevAdsp]));
    CHECK(sys::IsId(L"ACPI\\FTSX3680\\0", sys::kIds[sys::kDevTouch]));
}

// Battery Share, the light and a USB charger: never two of them.
static void Interlocks()
{
    using boost::Answer;
    using boost::Block;
    boost::PortSeen port;
    boost::LightSeen light;
    port.Is = light.Is = Answer::Known;
    const boost::PortSeen idle = port;
    CHECK(ForShare(port, light) == Block::None && ForLight(port) == Block::None);
    // 1: a USB charger, in every way it can show
    const auto usb = [&](auto change) { boost::PortSeen p = idle; change(p.Status); CHECK(ForShare(p, light) == Block::Usb && ForLight(p) == Block::None); };
    usb([](EPIPORT_STATUS& s) { s.Flags = EPIPORT_FLAG_ONLINE; });
    usb([](EPIPORT_STATUS& s) { s.Flags = EPIPORT_FLAG_CHARGING; });
    usb([](EPIPORT_STATUS& s) { s.Valid = EPIPORT_VALID_VBUS; s.VbusMv = 1000; });
    usb([](EPIPORT_STATUS& s) { s.Valid = EPIPORT_VALID_VBUS; s.UsbOnline = 1; });
    usb([](EPIPORT_STATUS& s) { s.Valid = EPIPORT_VALID_USB; s.Partner = EPIPORT_PARTNER_CHARGER; });
    usb([](EPIPORT_STATUS& s) { s.ReverseBlocker = EPIPORT_REVERSE_USB; });
    port.Status.Valid = EPIPORT_VALID_VBUS;
    port.Status.VbusMv = 120;                   // what is left on an empty port
    CHECK(ForShare(port, light) == Block::None);
    // 2: the light, steady or as a flash, and by another program
    for (const ULONG mode : {EPIFLASH_MODE_TORCH, EPIFLASH_MODE_FLASH}) { light.Status.Mode = mode; CHECK(ForShare(idle, light) == Block::Light); }
    light.Status.Mode = EPIFLASH_MODE_OFF;
    light.Status.Blocked = EPIFLASH_BLOCK_IN_USE;
    CHECK(ForShare(idle, light) == Block::Light);
    light.Status = {};
    // 3: Battery Share, as the driver or as the firmware sees it
    port = idle;
    port.Status.Flags = EPIPORT_FLAG_REVERSE;
    CHECK(ForLight(port) == Block::Share);
    port.Status.Flags = 0; port.Status.Valid = EPIPORT_VALID_WIRELESS; port.Status.TxOn = 1;
    CHECK(ForLight(port) == Block::Share);
    // A driver that is there but does not answer: rather not. One that is not installed is no obstacle.
    port = idle;
    port.Is = Answer::Unknown;
    CHECK(ForShare(port, light) == Block::Unknown && ForLight(port) == Block::Unknown);
    light.Is = Answer::Unknown;
    CHECK(ForShare(idle, light) == Block::Unknown);
    light.Is = port.Is = Answer::Absent;
    CHECK(ForShare(idle, light) == Block::None && ForLight(port) == Block::None);
    for (const Block b : {Block::Usb, Block::Light, Block::Share, Block::Unknown}) CHECK(*boost::Text(b, true) && *boost::Text(b, false));

    // The devices: refused before the driver is asked. There is no driver here, so an answer of its own would be another one.
    {
        boost::PortSeen p = idle;
        boost::LightSeen l;
        l.Is = Answer::Known;
        boost::Guard guard([&] { return p; }, [&] { return l; });
        port::PortDevice share(guard);
        flash::FlashDevice torch(guard);
        CHECK(share.SetReverse(true) == port::Dev::Gone && torch.Torch(100) == ERROR_INVALID_HANDLE && torch.Flash(200, 100) == ERROR_INVALID_HANDLE);
        l.Status.Mode = EPIFLASH_MODE_TORCH;
        CHECK(share.SetReverse(true) == port::Dev::LightOn && share.SetReverse(false) == port::Dev::Gone);          // off gets through
        CHECK(torch.Torch(200) == ERROR_INVALID_HANDLE);                    // another brightness
        l.Status.Mode = EPIFLASH_MODE_OFF;
        p.Status.Flags = EPIPORT_FLAG_ONLINE;
        CHECK(share.SetReverse(true) == port::Dev::UsbOn);
        p.Status.Flags = EPIPORT_FLAG_REVERSE;
        CHECK(torch.Torch(300) == flash::kErrorShareOn && torch.Flash(200, 100) == flash::kErrorShareOn && torch.Off() == ERROR_INVALID_HANDLE);
        p.Is = Answer::Unknown;
        CHECK(torch.Torch(10) == flash::kErrorUnsure && share.SetReverse(true) == port::Dev::Unsure);
    }
    // Two threads that switch as fast as they can, on simulated hardware
    {
        std::atomic<bool> shareOn{false}, lightOn{false}, both{false};
        std::atomic<int> shares{0}, lights{0};
        boost::Guard guard([&] { boost::PortSeen s; s.Is = Answer::Known; s.Status.Flags = shareOn ? EPIPORT_FLAG_REVERSE : 0u; return s; },
                           [&] { boost::LightSeen s; s.Is = Answer::Known; s.Status.Mode = lightOn ? EPIFLASH_MODE_TORCH : EPIFLASH_MODE_OFF; return s; });
        const auto hammer = [&](bool share) {
            std::atomic<bool>& mine = share ? shareOn : lightOn;
            const std::atomic<bool>& other = share ? lightOn : shareOn;
            const auto on = [&] { std::this_thread::yield(); mine = true; if (other) both = true; ++(share ? shares : lights); };
            for (int i = 0; i < 20000; ++i) { (void)(share ? guard.Share(on) : guard.Light(on)); if (shareOn && lightOn) both = true; if (i % 3 == 0) std::this_thread::yield(); mine = false; }
        };
        std::thread a(hammer, true), b(hammer, false);
        a.join();
        b.join();
        CHECK(!both && shares > 0 && lights > 0);
    }
    // The controllers: a refused wish leaves everything off and keeps the driver.
    FakePort d;
    d.Answer = port::Dev::LightOn;
    port::Controller c(d, {}, false);
    c.Step(0);
    port::Wish w = c.State().Now;
    w.Reverse = true;
    c.Want(w, 1, 1);
    c.Step(2);
    CHECK(c.State().Connected && !c.State().Now.Reverse && c.State().Last == port::Trouble::Reverse && c.State().Why == port::Dev::LightOn && c.State().Handled == 1);
    FakeFlash f;
    f.Answer = flash::kErrorShareOn;
    flash::Controller lamp(f);
    for (const flash::Wish::Kind kind : {flash::Wish::Kind::Torch, flash::Wish::Kind::Strobe}) {
        const flash::Wish wish{kind, 300};
        lamp.Step(&wish, 1, 0);
        CHECK(lamp.State().Connected && !lamp.State().Lit() && lamp.State().Error == flash::kErrorShareOn && f.Flashes == 0);
    }
    // What the page and the tray menu go by
    Model m;
    Settings s;
    m.Port.Connected = m.Flash.Connected = true;
    CHECK(ShareBlock(m) == Block::None && LightBlock(s, m) == Block::None);
    m.TorchOn = true;                           // only wished yet
    CHECK(ShareBlock(m) == Block::Light);
    m.TorchOn = false;
    m.Port.Status.Flags = EPIPORT_FLAG_ONLINE;
    CHECK(ShareBlock(m) == Block::Usb);
    s.Port.Reverse = true;
    CHECK(LightBlock(s, m) == Block::Share);
    s.Port.Reverse = false;
    m.Port.Status.Flags = EPIPORT_FLAG_REVERSE;
    CHECK(LightBlock(s, m) == Block::Share);
}

// EpiPort 1.0.0.8 and EpiFlash 1.0.0.3 have an interlock of their own and say so.
static void DriverInterlock()
{
    // EPIPORT_REVERSE_FLASH: a reason everywhere
    CHECK(std::wstring(port::StopReason(EPIPORT_REVERSE_FLASH, true)) == L"背面ライト点灯中" && std::wstring(port::StopReason(EPIPORT_REVERSE_FLASH, false)) == L"Rear flashlight is on");
    CHECK(std::wstring(port::BlockerHint(EPIPORT_REVERSE_FLASH, true)) == L"背面ライト点灯中" && std::wstring(port::BlockerHint(EPIPORT_REVERSE_FLASH, false)) == L"Rear flashlight is on");
    CHECK(port::NoticeText({port::Notice::Kind::ShareStopped, EPIPORT_REVERSE_FLASH}, false) == L"Reason: Rear flashlight is on");
    for (ULONG why = EPIPORT_REVERSE_LOW_BATTERY; why <= EPIPORT_REVERSE_FLASH; ++why) CHECK(why == EPIPORT_REVERSE_USER || (*port::StopReason(why, true) && *port::StopReason(why, false)));
    // The driver ends Battery Share because the camera app uses the flash: one notification with the reason.
    FakePort d;
    port::Controller c(d, {}, false);
    port::Notifier notes;
    d.S.Flags = EPIPORT_FLAG_REVERSE;
    c.Step(0);
    (void)notes.Step(c.State());
    d.S.Flags = 0; d.S.ReverseStops = 1; d.S.LastReverseStop = EPIPORT_REVERSE_FLASH;
    c.Step(1);
    const port::Notice n = notes.Step(c.State());
    CHECK(n.What == port::Notice::Kind::ShareStopped && n.Reason == EPIPORT_REVERSE_FLASH);
    boost::PortSeen port;
    boost::LightSeen light;
    port.Is = light.Is = boost::Answer::Known;
    port.Status.ReverseBlocker = EPIPORT_REVERSE_FLASH;
    CHECK(ForShare(port, light) == boost::Block::Light);

    // EPIFLASH_BLOCK_REVERSE alone is no trouble, neither while Battery Share is on, nor when it is left over afterwards.
    const auto lamp = [](const Model& m) { for (const HealthItem& i : Doctor(m, false).Run().Drivers) if (i.Id == sys::kDevFlash) return i; CHECK(false); return HealthItem{}; };
    Model m = Healthy();
    m.Flash.Status.Blocked = EPIFLASH_BLOCK_REVERSE;
    m.Port.Status.Flags |= EPIPORT_FLAG_REVERSE;
    CHECK(HealthOf(m, sys::kDevFlash) == sys::Health::Online && lamp(m).Is == Grade::Ok && lamp(m).Note.find(L"Battery Share") != std::wstring::npos && Doctor(m, false).Run().Worst() == Grade::Ok);
    CHECK(LightBlock(Settings{}, m) == boost::Block::Share && ShareBlock(m) == boost::Block::None);
    m.Port.Status.Flags &= ~EPIPORT_FLAG_REVERSE;
    CHECK(HealthOf(m, sys::kDevFlash) == sys::Health::Online && lamp(m).Is == Grade::Ok && lamp(m).Note.find(L"Battery Share") == std::wstring::npos);
    CHECK(LightBlock(Settings{}, m) == boost::Block::None);                 // the light can be switched on again
    light.Status.Blocked = EPIFLASH_BLOCK_REVERSE;
    port.Status = {};
    CHECK(ForShare(port, light) == boost::Block::None);                     // and Battery Share, too
    // Any other bit is still trouble, also together with this one.
    for (const ULONG bit : {EPIFLASH_BLOCK_MAP, EPIFLASH_BLOCK_VERSION, EPIFLASH_BLOCK_NO_APID, EPIFLASH_BLOCK_OWNER, EPIFLASH_BLOCK_AMBIGUOUS, EPIFLASH_BLOCK_READ, EPIFLASH_BLOCK_ID, EPIFLASH_BLOCK_FAULT}) {
        m.Flash.Status.Blocked = bit | EPIFLASH_BLOCK_REVERSE;
        CHECK(HealthOf(m, sys::kDevFlash) == sys::Health::Fault && lamp(m).Is == Grade::Error && lamp(m).Note == Ui::Print(L"BLOCKED 0x%04lX", m.Flash.Status.Blocked));
    }
}

struct FakeTouch final : ITouchDevice {
    bool Exists = false;
    DWORD StatusError = ERROR_SUCCESS;
    FT3680_STATUS St = {};
    int Configs = 0, Proxes = 0;
    bool LastDt2w = false, LastGuard = true, LastNear = false;
    bool Open() override { return Exists; }
    void Close() override {}
    DWORD ReadStatus(FT3680_STATUS* status) override { if (StatusError == ERROR_SUCCESS) *status = St; return StatusError; }
    DWORD SetConfig(bool dt2w, bool pocketGuard) override { ++Configs; LastDt2w = dt2w; LastGuard = pocketGuard; return ERROR_SUCCESS; }
    DWORD SetProximity(bool nearObj) override { ++Proxes; LastNear = nearObj; return ERROR_SUCCESS; }
};

static void TouchWake()
{
    Settings defaults;
    CHECK(!defaults.Touch.DoubleTapToWake && defaults.Touch.ProximityPocketGuard);
    CHECK(std::wstring(kVersion) == L"1.0.0.11");

    // Truth table for event-driven proximity subscription (zero idle power).
    CHECK(!NeedProximitySubscription(false, false, false));
    CHECK(!NeedProximitySubscription(false, false, true));
    CHECK(!NeedProximitySubscription(false, true, false));
    CHECK(!NeedProximitySubscription(false, true, true));
    CHECK(!NeedProximitySubscription(true, false, false));
    CHECK(!NeedProximitySubscription(true, false, true));
    CHECK(!NeedProximitySubscription(true, true, false));
    CHECK(NeedProximitySubscription(true, true, true));

    FakeTouch dev;
    TouchController c(dev);
    c.Step(true);
    CHECK(!c.State().Connected && !c.State().OldDriver);

    // Old driver (wrong length / version).
    dev.Exists = true;
    dev.StatusError = ERROR_BAD_LENGTH;
    c.Retry();
    c.Step(true);
    CHECK(!c.State().Connected && c.State().OldDriver);

    dev.StatusError = ERROR_SUCCESS;
    dev.St.Version = 99;
    c.Retry();
    c.Step(true);
    CHECK(!c.State().Connected && c.State().OldDriver);

    // Compatible FT3680Touch 24.0.0.5+
    dev.St.Version = FT3680_IOCTL_VERSION;
    dev.St.Flags = FT3680_FLAG_READY | FT3680_FLAG_SPB_HARDWARE;
    dev.St.WakeCount = 3;
    dev.St.PocketBlockedCount = 2;
    c.Retry();
    c.Step(true);
    CHECK(c.State().Connected && !c.State().OldDriver);
    CHECK(c.State().Status.WakeCount == 3 && c.State().Status.PocketBlockedCount == 2);
    CHECK(dev.Configs == 1 && !dev.LastDt2w && dev.LastGuard);

    c.SyncConfig(true, true);
    c.SetProximity(true);
    c.Step(false);
    CHECK(dev.Configs == 2 && dev.LastDt2w && dev.LastGuard);
    CHECK(dev.Proxes == 1 && dev.LastNear);

    dev.St.WakeCount = 4;
    c.Step(true);
    CHECK(c.State().Status.WakeCount == 4);
}

static void CellularAndUfs()
{
    namespace NO = ABI::Windows::Networking::NetworkOperators;
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_Active) == sys::SimSlotState::Active);
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_ActiveEsim) == sys::SimSlotState::Active);
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_Off) == sys::SimSlotState::Ready);
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_NotReady) == sys::SimSlotState::Ready);
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_Empty) == sys::SimSlotState::Empty);
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_OffEmpty) == sys::SimSlotState::Empty);
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_ActiveEsimNoProfile) == sys::SimSlotState::Empty);
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_Error) == sys::SimSlotState::Error);
    CHECK(sys::MapSlotState(NO::MobileBroadbandSlotState_Unknown) == sys::SimSlotState::Unknown);

    CHECK(sys::MapRegState(NO::NetworkRegistrationState_Home) == sys::RegState::Home);
    CHECK(sys::MapRegState(NO::NetworkRegistrationState_Roaming) == sys::RegState::Roaming);
    CHECK(sys::MapRegState(NO::NetworkRegistrationState_Searching) == sys::RegState::Searching);
    CHECK(sys::MapRegState(NO::NetworkRegistrationState_Denied) == sys::RegState::Denied);
    CHECK(sys::MapRegState(NO::NetworkRegistrationState_Deregistered) == sys::RegState::Deregistered);
    CHECK(sys::MapRegState(NO::NetworkRegistrationState_None) == sys::RegState::None);

    CHECK(sys::MapDataClass(NO::DataClasses_NewRadioStandalone | NO::DataClasses_LteAdvanced) == L"5G SA");
    CHECK(sys::MapDataClass(NO::DataClasses_NewRadioNonStandalone | NO::DataClasses_LteAdvanced) == L"5G NSA");
    CHECK(sys::MapDataClass(NO::DataClasses_LteAdvanced) == L"LTE");
    CHECK(sys::MapDataClass(NO::DataClasses_Hsdpa | NO::DataClasses_Hsupa) == L"HSPA");
    CHECK(sys::MapDataClass(NO::DataClasses_Umts) == L"UMTS");
    CHECK(sys::MapDataClass(NO::DataClasses_Custom, L"NR-Custom") == L"NR-Custom");
    CHECK(sys::MapDataClass(NO::DataClasses_None).empty());

    CHECK(sys::MapSignalBarsToPercent(0) == 0 && sys::MapSignalBarsToPercent(4) == 80 && sys::MapSignalBarsToPercent(5) == 100);
    CHECK(!sys::MapSignalBarsToPercent(-1).has_value() && !sys::MapSignalBarsToPercent(6).has_value());

    CHECK(sys::MapSwitchStatus(S_OK, NO::MobileBroadbandModemStatus_Success) == sys::SimSwitchResult::Ok);
    CHECK(sys::MapSwitchStatus(S_OK, NO::MobileBroadbandModemStatus_Busy) == sys::SimSwitchResult::Busy);
    CHECK(sys::MapSwitchStatus(S_OK, NO::MobileBroadbandModemStatus_NoDeviceSupport) == sys::SimSwitchResult::Unsupported);
    CHECK(sys::MapSwitchStatus(S_OK, NO::MobileBroadbandModemStatus_OtherFailure) == sys::SimSwitchResult::Failed);
    CHECK(sys::MapSwitchStatus(E_ACCESSDENIED, 0) == sys::SimSwitchResult::Denied);
    CHECK(sys::MapSwitchStatus(E_NOINTERFACE, 0) == sys::SimSwitchResult::Unsupported);
    CHECK(sys::MapSwitchStatus(E_FAIL, 0) == sys::SimSwitchResult::Failed);

    sys::CellularInfo ci;
    CHECK(!sys::CanSwitchSimSlot(ci, 1, false));
    ci.Present = true; ci.SlotSwitchingSupported = true; ci.SlotCount = 2; ci.CurrentSlot = 0;
    ci.SlotStates[0] = sys::SimSlotState::Active; ci.SlotStates[1] = sys::SimSlotState::Ready;
    CHECK(!sys::CanSwitchSimSlot(ci, 0, false));
    CHECK(sys::CanSwitchSimSlot(ci, 1, false));
    CHECK(!sys::CanSwitchSimSlot(ci, 1, true));
    ci.SlotStates[1] = sys::SimSlotState::Empty;
    CHECK(!sys::CanSwitchSimSlot(ci, 1, false));
    ci.SlotStates[1] = sys::SimSlotState::Ready; ci.SlotCount = 1;
    CHECK(!sys::CanSwitchSimSlot(ci, 1, false));
    CHECK(sys::CanSwitchSimSlot(sys::CellularInfo{}, 2, false) == false);

    // UFS JSON round-trip & helpers
    sys::UfsInfo src;
    src.LiveStatsOk = true; src.ActiveFilterCount = 6; src.UfsDisksSeen = 6; src.UfsUnresolvedSeen = 0;
    src.ProtectedLunMask = 0x3E; src.UnmapSwallowed = 0x123456789ULL; src.WriteBlocked = 7;
    src.ModeSenseWpPatched = 42; src.IsWritableBlocked = 3;
    src.HealthOk = true; src.FlagsOk = true; src.PreEolInfo = uint8_t{0x02}; src.LifeTimeEstA = uint8_t{0x03}; src.LifeTimeEstB = uint8_t{0x01};
    src.PermanentWpEn = uint8_t{0}; src.PowerOnWpEn = uint8_t{1}; src.BackgroundOpsEn = uint8_t{1};
    const std::string json = sys::SerializeUfsLive(src);
    CHECK(json.find('\\') == std::string::npos);

    sys::UfsInfo dst;
    dst.DisableDeleteNotify = 1; dst.HiberbootEnabled = 0; dst.LowerFilterPresent = true; dst.ServiceStart = 0; dst.LiveNeedsAdmin = true;
    CHECK(sys::ParseUfsLive(json, &dst));
    CHECK(dst.DisableDeleteNotify == 1u && dst.HiberbootEnabled == 0u && dst.LowerFilterPresent == true && dst.ServiceStart == 0u);
    CHECK(!dst.LiveNeedsAdmin && dst.LiveStatsOk && dst.ProtectedLunMask == 0x3E);
    CHECK(dst.UnmapSwallowed == 0x123456789ULL && dst.WriteBlocked == 7 && dst.ModeSenseWpPatched == 42 && dst.IsWritableBlocked == 3);
    CHECK(dst.HealthOk && dst.FlagsOk && dst.PreEolInfo == 0x02 && dst.LifeTimeEstA == 0x03 && dst.LifeTimeEstB == 0x01);
    CHECK(dst.PermanentWpEn == 0 && dst.PowerOnWpEn == 1 && dst.BackgroundOpsEn == 1);
    CHECK(!sys::ParseUfsLive("{\"format\":\"wrong\"}", &dst));
    CHECK(!sys::ParseUfsLive("{bad", &dst));

    CHECK(sys::UfsPreEolText(0x01, false).find(L"Normal") != std::wstring::npos);
    CHECK(sys::UfsPreEolText(0x02, true).find(L"注意") != std::wstring::npos);
    CHECK(sys::UfsPreEolText(0x03, false).find(L"Critical") != std::wstring::npos);
    CHECK(sys::UfsLifeTimeText(0x01) == L"0\u201310%");
    CHECK(sys::UfsLifeTimeText(0x02) == L"10\u201320%");
    CHECK(sys::UfsLifeTimeText(0x0B) == L">100%");
    CHECK(sys::UfsLunMaskText(0x3E) == L"0x3E (LUN 1\u20135 R/O)");
    CHECK(sys::UfsLunMaskText(0x2A) == L"0x2A (LUN 1, 3, 5 R/O)");
    CHECK(sys::UfsLunMaskText(0x00) == L"0x00");

    // Host smoke checks (no phone required)
    const sys::CellularInfo hostCell = sys::QueryCellular();
    CHECK(hostCell.Known);
    const sys::UfsInfo hostUfs = sys::ReadUfs(false);
    CHECK(hostUfs.Known);
}

int main()
{
    DriverInterlock();
    Interlocks();
    Diagnosis();
    SettingsFile();
    TouchWake();
    CellularAndUfs();
    GlyphPlaces();
    GlyphControl();
    Sleeping();
    SharedAudio();
    Flash();
    Port();
    System();
    printf("logic_test: %d checks passed\n", g_checks);
    return 0;
}
