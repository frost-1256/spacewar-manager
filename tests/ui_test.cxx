// SPDX-License-Identifier: MIT
//
// Runs the interface without a window: every page in two languages and several sizes, with simulated
// fingers. No text may be cut off, and no two texts may lie on each other.
//   ui_test.exe [DIRECTORY]           all parts, each in a process of its own; with DIRECTORY also pictures (PNG)
//   ui_test.exe --part N [DIRECTORY]  one part
#include "check.hxx"
#include "../src/app/view.hxx"
#include <wincodec.h>
#include <memory>

using namespace epi;
using namespace epi::app;
using ui::Event;
using Microsoft::WRL::ComPtr;

static constexpr int64_t kTime = 1798423456;

// The phone at the charger, as its drivers answer.
static void Fill(Model* m)
{
    m->Port.Connected = true;
    m->Port.Polls = 1;
    EPIPORT_STATUS& s = m->Port.Status;
    s.Version = EPIPORT_VERSION;
    s.Valid = 0xFF;
    s.Flags = EPIPORT_FLAG_ONLINE | EPIPORT_FLAG_CHARGING | EPIPORT_FLAG_ATTACHED | EPIPORT_FLAG_EFFECT_SEEN | EPIPORT_FLAG_EPIPMIC;
    s.SocPct = 54; s.VoltageMv = 4383; s.RateMw = 10980; s.CurrentMa = 2506; s.TempDeciC = 391;
    s.RemainingMwh = 8920; s.FullMwh = 16514; s.DesignMwh = 16556; s.CycleCount = 12; s.AppliedPct = 100;
    s.Partner = EPIPORT_PARTNER_CHARGER; s.ChargerType = EPIPORT_CHARGER_PD; s.ContractMv = 9000; s.ContractMa = 3000;
    s.VbusMv = 9020; s.IbusMa = 1480; s.InputMw = 13350; s.ChargeMaxMa = 6547; s.UrsRole = 1; s.ReadRequests = 350; s.WriteRequests = 58;
    m->Port.Thermal.Valid = 0x7FFFFFF;
    m->Port.Thermal.GroupValid = 0x1FF;
    const LONG groups[EPIPORT_GROUPS] = {412, 446, 673, 631, 418, 415, 422, 409, 403};
    for (int i = 0; i < 9; ++i) m->Port.Thermal.Group[i] = groups[i];
    m->Port.Thermal.HottestDeciC = 673;
    m->Port.Eta = {port::Goal::Full, 65};
    for (int i = 0; i < 1440; ++i) {
        if (i > 500 && i < 560) continue;
        port::Sample v;
        v.Time = kTime - (1440 - i) * 60;
        const bool down = i < 700, up = !down && i < 900;
        v.Soc = static_cast<uint8_t>(down ? 90 - i / 11 : up ? 27 + (i - 700) * 53 / 200 : 80);
        v.State = down ? port::PowerState::OnBattery : up ? port::PowerState::Charging : port::PowerState::LimitPaused;
        v.Mw = down ? -1500 - i % 7 * 100 : up ? 9000 : 0;
        v.Mv = 4000; v.DeciC = 290;
        m->History.Add(v);
    }
    for (int t = 0; t < 300; ++t) {
        port::Sample v;
        v.Time = kTime - 299 + t;
        v.Mw = static_cast<int>(4000 + 5000 * std::sin(t / 30.0)); v.Ma = v.Mw / 4; v.Mv = 4200; v.DeciC = static_cast<int16_t>(290 + t / 30); v.Soc = 54;
        v.Cpu = static_cast<int16_t>(470 + 60 * std::sin(t / 11.0)); v.Gpu = static_cast<int16_t>(430 + 25 * std::sin(t / 25.0)); v.Ddr = static_cast<int16_t>(410 + t / 20);
        v.State = v.Mw > 0 ? port::PowerState::Charging : port::PowerState::OnBattery;
        m->History.Add(v);
    }

    m->Glyph.Connected = m->Glyph.LiveCurrents = m->Glyph.Status.Ready = m->Glyph.Status.LampArray = true;
    m->Glyph.Currents.Current = m->Glyph.Status.Current = 160;
    for (uint32_t c = 0; c < glyph::kChannels; ++c) { m->Glyph.Currents.Active[c] = glyph::kScaling[c]; m->Glyph.Shown[c] = (glyph::kMaskWhite >> c & 1) != 0 ? static_cast<uint16_t>(500 + c * 210) : static_cast<uint16_t>(0); }
    m->Glyph.Status.Transfers = 81234;
    m->Glyph.Power = {54, true};
    m->Glyph.Audio.Kick = 0.9f; m->Glyph.Audio.Beat = 0.8f; m->Glyph.Audio.Level = 0.6f; m->Glyph.Audio.RmsDb = -18;
    for (uint32_t b = 0; b < led::kBands; ++b) m->Glyph.Audio.Bands[b] = 0.9f - 0.1f * static_cast<float>(b);

    m->Haptics.Connected = true;
    m->Haptics.Hits = 128; m->Haptics.Heat = 34; m->Haptics.Status.Plays = 412; m->Haptics.LastStrength = 90;
    m->Drums.Kick = 0.9f; m->Drums.Snare = 0.4f; m->Drums.Hat = 0.3f; m->Drums.Low = 0.7f; m->Drums.Mid = 0.5f; m->Drums.Level = 0.6f; m->Drums.Beat = 1;
    m->Flash.Connected = true;
    m->Flash.Status.Version = 1; m->Flash.Status.Lights = 7;

    m->Scanned = true;
    const wchar_t* versions[sys::kDevices] = {L"1.0.0.7", L"1.0.0.1", L"1.0.0.5", L"1.0.0.3", L"1.0.0.3", L"1.0.0.7", L"", L"1.0.0.4", L"1.0.0.1", L"1.1.0.2", L"20.19.41.1",
                                              L"1.0.0.3", L"1.0.0.7", L"1.0.0.5", L"1.0.0.9", L"1.0.0.5", L"1.0.0.6",
                                              L"1.0.0.12", L"1.0.0.26", L"1.0.0.3",
                                              L"10.0.22621.5", L"3.0.0.1234", L"1.0.1950.0", L"1.0.1950.0"};
    const wchar_t* instances[sys::kDevices] = {L"ROOT\\SYSTEM\\0003", L"ACPI\\QCOM0A8E\\0", L"ROOT\\HIDCLASS\\0000", L"ROOT\\SYSTEM\\0002", L"ROOT\\SYSTEM\\0004", L"ROOT\\CAMERA\\0000", L"", L"ROOT\\SYSTEM\\0001", L"ROOT\\SENSOR\\0000", L"ROOT\\MEDIA\\0000", L"ACPI\\AKAT0001\\0",
                                               L"ROOT\\BIOMETRIC\\0000", L"ROOT\\EPII2C\\0000", L"ACPI\\QCOM0A10\\2", L"ACPI\\QCOM0A10\\6", L"ACPI\\QCOM0A12\\0", L"ACPI\\QCOM0A10\\8",
                                               L"ACPI\\QCOM0A6A\\0", L"IPAB\\EPIMBB\\0", L"ROOT\\EPIRMTFSMEM\\0",
                                               L"ACPI\\FTSX3680\\0", L"WPSS\\0", L"ACPI\\QCOM0A6B\\0", L"ACPI\\QCOM0A1B\\0"};
    for (int i = 0; i < sys::kDevices; ++i) if (*versions[i]) { m->Devices.Devices[i].State = sys::Health::Online; m->Devices.Devices[i].Version = versions[i]; m->Devices.Devices[i].Instance = instances[i]; }
    for (sys::Health& h : m->Devices.Lenses) h = sys::Health::Online;
    m->Display = {L"\\\\.\\DISPLAY1", L"Epinephrine Adreno 642L", 1080, 2400, 120, 240, {60, 90, 120}};
    m->Rotation = sys::Rotation::On;
    m->Glyph.Status.ChipId = 2;
    m->Glyph.Diagnostics = led::DevDiagnostics{0, 0, 0, 4900, 6200, false};
    sys::PlatformInfo& w = m->Platform;
    w.Known = w.TestSigning.emplace(true);
    w.At = kTime; w.DwmMb = 182; w.AutoGuard = 0; w.SleepStudyDisabled = 1; w.HibernateEnabled = 0; w.SlateMode = 0; w.Qci2cStart = 4; w.UptimeSeconds = 7200; w.Windows = L"10.0.26100.4349";
    w.WbioSrvcState = SERVICE_RUNNING; w.FodOverlayState = SERVICE_RUNNING; w.FpEngineAdapter = true; w.QcTreeFsListener = 0;
    m->Cellular.Known = true; m->Cellular.Present = true; m->Cellular.SlotCount = 2; m->Cellular.CurrentSlot = 0;
    m->Cellular.SlotStates[0] = sys::SimSlotState::Active; m->Cellular.SlotStates[1] = sys::SimSlotState::Ready;
    m->Cellular.ProviderName = L"SoftBank"; m->Cellular.ProviderId = L"44020"; m->Cellular.Registration = sys::RegState::Home;
    m->Cellular.DataClass = L"LTE"; m->Cellular.SignalPercent = 80; m->Cellular.SlotSwitchingSupported = true;
    m->Cellular.ModemServiceState = SERVICE_RUNNING;
    m->Ufs.Known = true; m->Ufs.DisableDeleteNotify = 1; m->Ufs.HiberbootEnabled = 0; m->Ufs.LowerFilterPresent = true; m->Ufs.ServiceStart = 0;
    m->Ufs.LiveStatsOk = true; m->Ufs.ActiveFilterCount = 6; m->Ufs.UfsDisksSeen = 6; m->Ufs.ProtectedLunMask = 0x3E;
    m->Ufs.UnmapSwallowed = 142; m->Ufs.WriteBlocked = 0; m->Ufs.ModeSenseWpPatched = 37;
    m->Ufs.HealthOk = true; m->Ufs.FlagsOk = true; m->Ufs.PreEolInfo = uint8_t{0x01}; m->Ufs.LifeTimeEstA = uint8_t{0x02}; m->Ufs.LifeTimeEstB = uint8_t{0x02};
    m->Ufs.PermanentWpEn = uint8_t{0}; m->Ufs.PowerOnWpEn = uint8_t{1}; m->Ufs.BackgroundOpsEn = uint8_t{1};
    m->AudioText = L"Speakers (Nothing Phone (1) Audio)";
    m->AutoStart = true;
}
static void ShareOn(Model* m, Settings* s)
{
    EPIPORT_STATUS& p = m->Port.Status;
    p.Flags = EPIPORT_FLAG_REVERSE | EPIPORT_FLAG_EPIPMIC;
    p.RateMw = -6230; p.CurrentMa = -1540; p.VoltageMv = 4046; p.Partner = p.ChargerType = 0; p.Valid &= ~EPIPORT_VALID_CONTRACT; p.VbusMv = 120; p.IbusMa = 0;
    p.TxOn = 1; p.TxMv = 5100; p.TxMa = 480; p.TxStatus = 2;
    m->Port.Eta = {port::Goal::Empty, 190};
    m->Flash.Status.Blocked = EPIFLASH_BLOCK_REVERSE;       // the interlock of the driver: no error
    s->Port.Reverse = true;
}

// The sensors do not start any more, the touch driver has failed, and the desktop has grown.
static void Degrade(Model* m)
{
    m->Platform.AutoGuard = 1; m->Platform.SensorRpcState = EpiRpcAutoBlocked; m->Platform.UptimeSeconds = 25;
    m->Platform.DwmMb = 512; m->Platform.HibernateEnabled = 1; m->Platform.SleepStudyDisabled.reset(); m->Platform.Qci2cStart = 3;
    m->Devices.Devices[sys::kDevTouch].State = sys::Health::Fault; m->Devices.Devices[sys::kDevTouch].Problem = 10;
    m->Devices.Devices[sys::kDevAudio] = {};
    m->Devices.Devices[sys::kDevPort].Version = L"1.0.0.6";
    m->Devices.Lenses[2] = sys::Health::Absent;
    m->Glyph.Status.Failures = 3; m->Glyph.Diagnostics->Timeouts = 2;
    m->Flash.Status.LastFault = 0x1000; m->Haptics.Status.BusErrors = 4;
    m->Port.Status.FailedRequests = 12; m->Port.Status.TempDeciC = 431; m->Port.Thermal.HottestDeciC = 871;
}

static void Unplug(Model* m)
{
    EPIPORT_STATUS& p = m->Port.Status;
    p.Flags = EPIPORT_FLAG_EPIPMIC;
    p.RateMw = -2230; p.CurrentMa = -540; p.Partner = p.ChargerType = 0; p.Valid &= ~EPIPORT_VALID_CONTRACT; p.VbusMv = 120; p.IbusMa = 0;
}

struct Rig {
    ComPtr<ID2D1Factory> D2d;
    ComPtr<IDWriteFactory> Write;
    ComPtr<IWICImagingFactory> Wic;
    ComPtr<IWICBitmap> Bitmap;
    ComPtr<ID2D1RenderTarget> Target;
    Gui G;
    View V;
    Settings S;
    Model M;
    float W = 0, H = 0;
    double Now = 1;
    Requests Last;                              // everything since it was cleared
    std::vector<Gui::Drawn> Texts;

    Rig()
    {
        static ComPtr<ID2D1Factory> d2d;        // making them is slow
        static ComPtr<IDWriteFactory> write;
        static ComPtr<IWICImagingFactory> wic;
        if (d2d) { D2d = d2d; Write = write; Wic = wic; }
        else {
        CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, D2d.GetAddressOf())));
        CHECK(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(Write.GetAddressOf()))));
        CHECK(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Wic))));
        d2d = D2d; write = Write; wic = Wic;
        }
        G.Write = Write.Get();
        Fill(&M);
        S.Port.LimitOn = true;
    }
    void Size(float w, float h, float scale = 1)
    {
        W = w;
        H = h;
        G.ForgetTarget();
        Target.Reset();
        Bitmap.Reset();
        CHECK(SUCCEEDED(Wic->CreateBitmap(static_cast<UINT>(w * scale), static_cast<UINT>(h * scale), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &Bitmap)));
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * scale, 96 * scale);
        CHECK(SUCCEEDED(D2d->CreateWicBitmapRenderTarget(Bitmap.Get(), props, &Target)));
    }
    void Send(Event::Kind kind, float x = 0, float y = 0, bool touch = false, float delta = 0, uint32_t code = 0)
    {
        Event e;
        e.What = kind; e.X = x; e.Y = y; e.Touch = touch; e.Delta = delta; e.Code = code;
        const Requests r = V.Run(G, nullptr, e, Now += 0.016, kTime, W, H, &S, M);
        Last.Changed |= r.Changed; Last.Port |= r.Port; Last.DropLegacy |= r.DropLegacy; Last.OpenCamera |= r.OpenCamera; Last.OpenDisplay |= r.OpenDisplay; Last.OpenSignIn |= r.OpenSignIn; Last.OpenCellular |= r.OpenCellular;
        Last.RestartDwm |= r.RestartDwm; Last.Hide |= r.Hide; Last.Exit |= r.Exit; Last.Rescan |= r.Rescan;
        Last.RefreshUfs |= r.RefreshUfs; Last.QueryUfsElevated |= r.QueryUfsElevated;
        if (r.SwitchSim) Last.SwitchSim = r.SwitchSim;
        if (r.Hz) Last.Hz = r.Hz;
        if (r.Flash) Last.Flash = r.Flash;
        if (r.Play) Last.Play = r.Play;
        if (r.AutoStart) Last.AutoStart = r.AutoStart;
        if (r.Rotation) Last.Rotation = r.Rotation;
        Last.Diagnose |= r.Diagnose; Last.ClearGuard |= r.ClearGuard;
        if (!r.Copy.empty()) Last.Copy = r.Copy;
    }
    void Tap(float x, float y, bool touch = true) { Send(Event::Kind::Down, x, y, touch); Send(Event::Kind::Up, x, y, touch); }
    void Draw()
    {
        Send(Event::Kind::None);                // now the cards know their height
        Texts.clear();
        G.Audit = &Texts;
        Target->BeginDraw();
        (void)V.Run(G, Target.Get(), {}, Now += 0.016, kTime, W, H, &S, M);
        CHECK(SUCCEEDED(Target->EndDraw()));
        G.Audit = nullptr;
    }
    // Every text is complete, inside the window, and alone in its place.
    void Look(const wchar_t* where)
    {
        const auto fail = [&](const wchar_t* what, const Gui::Drawn& a, const std::wstring& b) {
            _setmode_utf8();
            wprintf(L"%ls: %ls: \"%ls\" %ls (%.0f %.0f %.0f %.0f)\n", where, what, a.Text.c_str(), b.c_str(), a.Ink.left, a.Ink.top, a.Ink.right, a.Ink.bottom);
            ++Bad;
        };
        for (size_t i = 0; i < Texts.size(); ++i) {
            const Gui::Drawn& a = Texts[i];
            if (a.Cut) fail(L"cut", a, L"");
            if ((a.Ink.left < -1 || a.Ink.right > W + 1)) fail(L"outside", a, L"");
            for (size_t k = i + 1; k < Texts.size(); ++k) {
                const Gui::Drawn& b = Texts[k];
                // Line boxes are a little higher than the letters.
                const float x = std::min(a.Ink.right, b.Ink.right) - std::max(a.Ink.left, b.Ink.left), y = std::min(a.Ink.bottom, b.Ink.bottom) - std::max(a.Ink.top, b.Ink.top);
                if (x > 1 && y > 4.5f) fail(L"overlap", a, L"<> " + b.Text);
            }
        }
        g_checks += static_cast<int>(Texts.size());
    }
    void Save(const std::wstring& path)
    {
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        CHECK(SUCCEEDED(Wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)));
        CHECK(SUCCEEDED(Wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)));
        CHECK(SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->WriteSource(Bitmap.Get(), nullptr)));
        CHECK(SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()));
    }
    static void _setmode_utf8() { SetConsoleOutputCP(CP_UTF8); setlocale(LC_ALL, ".UTF8"); }
    static inline int Bad = 0;
};

static const wchar_t* const kFiles[kTabs] = {L"0_dashboard", L"1_power", L"2_glyph", L"3_haptics", L"4_camera", L"5_diagnostics", L"6_system"};

// The whole page at once, whatever its length.
static void Whole(Rig& r, float w, const std::wstring& name, const std::wstring& directory, bool save)
{
    r.Size(w, 700, 0.25f);
    r.Send(Event::Kind::None);
    r.Send(Event::Kind::None);
    const float frame = View::Wide(w, 700) ? 0.0f : View::kHeader + View::kTabBar;
    const float height = std::max(View::Wide(w, 700) ? 640.0f : 0.0f, std::ceil(r.G.ContentHeight() + frame));
    r.Size(w, height, save ? 1.5f : 0.25f);
    r.Draw();
    r.Look(name.c_str());
    if (save) r.Save(directory + L"\\" + name + L".png");
}

// part: a tab, or a special case
static constexpr int kPageParts = 2 * (kTabs + 5);
static void Pages(int part, bool japanese, const std::wstring& directory)
{
    const bool save = !directory.empty();
    const struct { float W, H; const wchar_t* Name; } sizes[] = {{420, 840, L"portrait"}, {960, 640, L"landscape"}, {840, 420, L"phone_side"}, {340, 740, L"small"}, {1500, 900, L"large"}};
    const wchar_t* language = japanese ? L"_ja" : L"_en";
    if (part < kTabs) {
        for (int tab = part; tab <= part; ++tab) {
            for (const auto& size : sizes) {
                Rig r;
                r.S.App.Language = japanese ? 2 : 1;
                r.V.Open(tab);
                const std::wstring name = std::wstring(kFiles[tab]) + L"_" + size.Name + language;
                const bool wanted = save && (size.Name == sizes[0].Name || size.Name == sizes[1].Name || (size.Name == sizes[2].Name && tab == 0));
                r.Size(size.W, size.H, wanted ? 2.0f : 0.25f);
                r.Draw();
                r.Look(name.c_str());
                if (wanted) r.Save(directory + L"\\" + name + L".png");
                if (size.W != 840) Whole(r, size.W, std::wstring(L"full_") + name, directory, save && (size.W == 420 || size.W == 960));
            }
        }
    } else if (part == kTabs || part == kTabs + 4) {
        // Battery share with its warning, the torch, and the light at work
        for (const float w : {part == kTabs ? 420.0f : 960.0f}) {
            Rig r;
            r.S.App.Language = japanese ? 2 : 1;
            ShareOn(&r.M, &r.S);
            r.Size(w, w == 420 ? 840.0f : 640.0f, 2);
            const std::wstring name = std::wstring(L"0_dashboard_share_") + (w == 420 ? L"portrait" : L"landscape") + language;
            r.Draw();
            r.Look(name.c_str());
            if (save) r.Save(directory + L"\\" + name + L".png");
            for (const float other : {w, w == 420 ? 340.0f : 1500.0f}) {         // the light keeps battery share from starting
                Rig lit;
                lit.S.App.Language = r.S.App.Language;
                Unplug(&lit.M);
                lit.M.TorchOn = true;
                lit.M.Flash.Status.Mode = EPIFLASH_MODE_TORCH; lit.M.Flash.Status.CurrentMa = 300; lit.M.Flash.Status.RemainingMs = 572000;
                Whole(lit, other, std::wstring(L"full_0_dashboard_light_on_") + (w == 420 ? L"portrait" : L"landscape") + language, directory, save && other == w);
                Whole(r, other, L"dashboard with battery share", directory, false);
                r.V.Open(kCamera);
                Whole(r, other, L"camera with battery share", directory, false);
                const auto calm = [&] { for (const Gui::Drawn& t : r.Texts) CHECK(t.Text.find(L"BLOCKED") == std::wstring::npos); };
                calm();
                r.M.Flash.Error = ERROR_ACCESS_DENIED;
                Whole(r, other, L"camera, refused by the driver", directory, false);
                r.M.Flash.Error = ERROR_SUCCESS;
                r.V.Open(kDiagnostics);
                Whole(r, other, std::wstring(L"full_5_diagnostics_share_") + (w == 420 ? L"portrait" : L"landscape") + language, directory, save && other == w);
                calm();
                r.V.Open(kDashboard);
                lit.V.Open(kPower);
                Whole(lit, other, L"power with light", directory, false);
            }
            for (const bool admin : {false, true}) {
                Rig bad;
                bad.S.App.Language = r.S.App.Language;
                Degrade(&bad.M);
                bad.M.Elevated = admin;
                bad.V.Open(kDiagnostics);
                for (const float other : {w, w == 420 ? 340.0f : 1500.0f}) Whole(bad, other, std::wstring(L"full_5_diagnostics_degraded_") + (w == 420 ? L"portrait" : L"landscape") + language, directory, save && !admin && other == w);
            }
            for (const int tab : {static_cast<int>(kPower), static_cast<int>(kCamera)}) {
                r.V.Open(tab);
                Whole(r, w, std::wstring(L"full_on_") + kFiles[tab] + (w == 420 ? L"_portrait" : L"_landscape") + language, directory, save && w == 420);
            }
        }
    } else if (part <= kTabs + 2) {
        // Every mode of the lights
        for (int mode = part - kTabs - 1; mode < static_cast<int>(led::Mode::Count); mode += 2) for (const float w : {420.0f, 960.0f}) {
            Rig r;
            r.S.App.Language = japanese ? 2 : 1;
            r.S.Glyph.ActiveMode = static_cast<led::Mode>(mode);
            for (int i = 0; i < 16; ++i) r.S.Glyph.Seq.Steps[static_cast<size_t>(i)][static_cast<size_t>(i)] = 4000;
            r.V.Open(kGlyph);
            Whole(r, w, L"mode_" + std::to_wstring(mode) + (w == 420 ? L"_portrait" : L"_landscape") + language, directory, save && japanese && w == 960);
        }
    } else {
        // Without any driver, on every page
        for (int tab = 0; tab < kTabs; ++tab) for (const float w : {360.0f, 960.0f}) {
            Rig r;
            r.M = {};
            r.S.App.Language = japanese ? 2 : 1;
            r.V.Open(tab);
            Whole(r, w, std::wstring(L"none_") + kFiles[tab] + (w == 360 ? L"_small" : L"_landscape") + language, directory, save && japanese && w == 360);
        }
    }
}

// Trouble of all kinds: nothing may be cut off then, either.
static void States(int language, int half)
{
    {
        Rig r;
        r.S.App.Language = language;
        const Model good = r.M;
        const auto all = [&](const wchar_t* what, int first = 0, int last = kTabs - 1) {
            for (int tab = first; tab <= last; ++tab) for (const float w : {360.0f, 840.0f}) {
                r.V.Open(tab);
                r.Size(w, 4000, 0.25f);
                r.Draw();
                r.Look((std::wstring(what) + L" " + kFiles[tab]).c_str());
            }
        };
        if (half == 0) {
        r.M.Port.OldDriver = true; r.M.Port.Connected = false; r.M.HapticsRefused = true; r.M.Haptics.Connected = false; r.M.Glyph.LastResult = led::DevResult::Hardware;
        r.M.Flash.Error = ERROR_ACCESS_DENIED; r.M.Flash.Status.Blocked = 0x100; r.M.Flash.Status.LastFault = 0x28; r.M.Flash.RestUntil = 1e9;
        r.M.Devices.Devices[sys::kDevCameraDiag].State = sys::Health::Online; r.M.Devices.Lenses[1] = sys::Health::Fault; r.M.Devices.Lenses[2] = sys::Health::Disabled;
        r.M.Devices.Devices[sys::kDevSensors].State = sys::Health::Fault; r.M.Devices.Devices[sys::kDevSensors].Problem = 10;
        r.M.Platform.AutoGuard = 1; r.M.Platform.UptimeSeconds = 60; r.M.Guard = {sys::GuardActionResult::StartFailed, ERROR_GEN_FAILURE}; r.M.Copied = -1; r.M.Platform.TestSigning = false; r.M.Platform.DwmMb = 333;
        r.M.Legacy = 7; r.M.Studios = 7; r.M.RateError = -2; r.M.Display.Rates = {60}; r.M.AutoStartFailed = r.M.DwmFailed = r.M.RotationFailed = r.M.Elevated = r.M.InputFailed = true;
        all(L"trouble");
        for (const bool elevated : {false, true}) {
            r.M.Elevated = elevated;
            for (const auto& outcome : std::initializer_list<sys::GuardOutcome>{
                     {sys::GuardActionResult::Ok, 0},
                     {sys::GuardActionResult::Cancelled, ERROR_CANCELLED},
                     {sys::GuardActionResult::ElevationFailed, ERROR_ACCESS_DENIED},
                     {sys::GuardActionResult::RegistryFailed, ERROR_ACCESS_DENIED},
                     {sys::GuardActionResult::OpenFailed, ERROR_FILE_NOT_FOUND}}) {
                r.M.Guard = outcome;
                r.M.Platform.AutoGuard = outcome.Result == sys::GuardActionResult::Ok ? 0 : 1;
                if (elevated) r.M.Platform.SensorRpcState = outcome.Result == sys::GuardActionResult::Ok ? static_cast<DWORD>(EpiRpcListening) : static_cast<DWORD>(EpiRpcAutoBlocked);
                else r.M.Platform.SensorRpcState.reset();
                for (const float w : {340.0f, 360.0f, 420.0f, 840.0f, 960.0f, 1500.0f}) {
                    r.V.Open(kDiagnostics);
                    r.Size(w, 4000, 0.25f);
                    r.Draw();
                    r.Look(L"guard");
                }
            }
        }
        r.M.Elevated = true;
        CHECK(HealthOf(r.M, sys::kDevPort) == sys::Health::Fault && HealthOf(r.M, sys::kDevFlash) == sys::Health::Fault && HealthOf(r.M, sys::kDevGpu) == sys::Health::Online);
        // Check::Qci2c UI rendering & grading across all 3 states (absent -> Ok, 4 -> Ok, 3/0 -> Error)
        r.M = good;
        for (const std::optional<DWORD> qci2c : {std::optional<DWORD>{}, std::optional<DWORD>{4}, std::optional<DWORD>{3}, std::optional<DWORD>{0}}) {
            r.M.Platform.Qci2cStart = qci2c;
            const Grade expected = (!qci2c || *qci2c == 4) ? Grade::Ok : Grade::Error;
            CHECK(Doctor(r.M, language == 2).Run().Checks[static_cast<size_t>(Check::Qci2c)].Is == expected);
            for (const float w : {340.0f, 420.0f, 960.0f}) {
                r.V.Open(kDiagnostics);
                r.Size(w, 4000, 0.25f);
                r.Draw();
                r.Look(L"qci2c");
            }
        }
        // Fingerprint & OSS QUPv3 states on Diagnostics & System
        for (int variant = 0; variant < 6; ++variant) {
            r.M = good;
            if (variant == 0) { r.M.Devices.Devices[sys::kDevFingerprint] = {}; r.M.Devices.Devices[sys::kDevQupI2cSpb] = {}; }
            else if (variant == 1) r.M.Devices.Devices[sys::kDevFingerprint].Version = L"1.0.0.2";
            else if (variant == 2) r.M.Platform.FpEngineAdapter = false;
            else if (variant == 3) { r.M.Platform.WbioSrvcState = SERVICE_STOPPED; r.M.Platform.FodOverlayState.reset(); }
            else if (variant == 4) r.M.Platform.QcTreeFsListener = 1;
            else r.M.Platform.Known = false;
            for (const int tab : {static_cast<int>(kDiagnostics), static_cast<int>(kSystem)}) {
                for (const float w : {340.0f, 420.0f, 960.0f}) {
                    r.V.Open(tab);
                    r.Size(w, 4000, 0.25f);
                    r.Draw();
                    r.Look(L"fingerprint");
                }
            }
        }
        // Cellular & UFS Guard states on Dashboard, System, and Diagnostics
        for (int variant = 0; variant < 6; ++variant) {
            r.M = good;
            if (variant == 0) { r.M.Cellular = {}; r.M.Ufs.LiveStatsOk = false; r.M.Ufs.LiveNeedsAdmin = true; r.M.Ufs.HealthOk = false; r.M.Ufs.FlagsOk = false; }
            else if (variant == 1) { r.M.CellularSwitching = true; r.M.Ufs.PreEolInfo = uint8_t{0x02}; r.M.Ufs.PowerOnWpEn = uint8_t{0}; r.M.Ufs.DisableDeleteNotify = 0; r.M.Ufs.HiberbootEnabled = 1; }
            else if (variant == 2) { r.M.SimSwitch = {sys::SimSwitchResult::Ok, 1, S_OK, 0}; r.M.Ufs.PreEolInfo = uint8_t{0x03}; r.M.Ufs.WriteBlocked = 5; r.M.UfsQuery = {sys::UfsQueryResult::Cancelled, ERROR_CANCELLED}; }
            else if (variant == 3) { r.M.SimSwitch = {sys::SimSwitchResult::Denied, 1, E_ACCESSDENIED, 1}; r.M.Cellular.Registration = sys::RegState::Searching; r.M.Cellular.ProviderName.clear(); r.M.UfsQuery = {sys::UfsQueryResult::Failed, ERROR_ACCESS_DENIED}; }
            else if (variant == 4) { r.M.SimSwitch = {sys::SimSwitchResult::Busy, 1, S_OK, 2}; r.M.Cellular.SlotStates[1] = sys::SimSlotState::Empty; r.M.Ufs.LowerFilterPresent = false; }
            else { r.M.SimSwitch = {sys::SimSwitchResult::Unsupported, 1, E_NOTIMPL, 3}; r.M.Cellular.DataClass = L"5G NSA"; r.M.Elevated = true; r.M.Ufs.PermanentWpEn = uint8_t{1}; }
            for (const int tab : {static_cast<int>(kDashboard), static_cast<int>(kSystem), static_cast<int>(kDiagnostics)}) {
                for (const float w : {340.0f, 420.0f, 960.0f}) {
                    r.V.Open(tab);
                    r.Size(w, 4000, 0.25f);
                    r.Draw();
                    r.Look(L"cellular_ufs");
                }
            }
        }
        return;
        }
        r.M = good;
        r.S.Port.CurrentOn = true; r.S.Port.Usb = port::Role::Auto; r.S.Graph.Metric = 3;
        if (half == 1) {
        r.M.Haptics.LastResult = motor::DevResult::Denied; r.M.Haptics.Status.Blocked = 0x90; r.M.Haptics.Heat = 88;
        r.M.Port.UcsiFailed = true; r.M.Port.Status.FailedRequests = 3; r.M.Port.Status.Flags |= EPIPORT_FLAG_REPLUG | EPIPORT_FLAG_LOW_BATTERY;
        r.M.Port.Status.Partner = r.M.Port.Status.ChargerType = r.M.Port.Status.UrsRole = 99;
        r.S.Port.CurrentOn = true; r.S.Port.Usb = port::Role::Auto; r.S.Graph.Metric = 3;
        for (ULONG why = 0; why < 11; ++why) {
            r.M.Port.Last = port::Trouble::Reverse; r.M.Port.Why = port::Dev::Charging;
            r.M.Port.Status.ReverseBlocker = why; r.M.Port.Status.ReverseRefused = 10 - why; r.M.Port.Status.LastReverseStop = why;
            r.Size(360, 4000, 0.25f);
            for (const int tab : {static_cast<int>(kDashboard), static_cast<int>(kPower)}) { r.V.Open(tab); r.Draw(); r.Look(L"blocker"); }
        }
        all(L"blocked");
        return;
        }
        r.S.Port.CurrentOn = false;
        for (ULONG& b : r.M.Port.Status.Blocked) b = 0x142;
        r.M.Port.Status.Valid = 0; r.M.Port.Thermal = {}; r.M.Port.Eta = {}; r.M.History = {}; r.M.Glyph.LiveCurrents = false;
        for (const port::Trouble t : {port::Trouble::Charge, port::Trouble::Role, port::Trouble::Reverse}) { r.M.Port.Last = t; r.M.Port.Why = port::Dev::Denied; if (t == port::Trouble::Charge) all(L"no data"); else all(L"no data", kPower, kPower); }
    }
}

// Presses everything on the page, one after the other. done: what is looked for. Nothing changes a
// setting silently.
template <class F> static bool Find(Rig& r, F done, bool backwards = false)
{
    const Settings before = r.S;
    const std::string text = SaveJson(r.S);
    const int tab = r.V.CurrentTab();
    std::vector<Rect> places;
    r.G.Places = &places;
    r.Send(Event::Kind::None);
    r.G.Places = nullptr;
    CHECK(places.size() > 5);
    if (backwards) std::reverse(places.begin(), places.end());
    for (const Rect& place : places) {
        r.Last = {};
        r.Tap((place.left + place.right) / 2, (place.top + place.bottom) / 2);
        if (done()) return true;
        CHECK(r.S.Port == before.Port || r.Last.Port);
        CHECK(r.Last.Changed || SaveJson(r.S) == text);
        r.S = before;
        if (r.G.KeypadOpen()) r.Send(Event::Kind::Char, 0, 0, false, 0, 0x1B);
        if (r.V.CurrentTab() != tab) r.V.Open(tab);
    }
    return false;
}
// A button that asks first: the restart must never come from one press, but from a second one.
static bool Restarts(int page)
{
    Rig r;                                      // nothing was pressed before
    r.V.Open(page);
    r.Size(420, 5000);
    r.Send(Event::Kind::None);
    const auto done = [&] { return r.Last.RestartDwm; };
    const auto places = [&] { std::vector<Rect> p; r.G.Places = &p; r.Send(Event::Kind::None); r.G.Places = nullptr; return p; };
    const auto tap = [&](const Rect& p) { r.Last = {}; r.Tap((p.left + p.right) / 2, (p.top + p.bottom) / 2); };
    const int tab = r.V.CurrentTab();
    for (const Rect& p : places()) {
        const size_t before = places().size();
        const Settings settings = r.S;
        tap(p);
        CHECK(!done());
        r.S = settings;
        if (r.V.CurrentTab() != tab) { r.V.Open(tab); continue; }
        if (r.G.KeypadOpen()) { r.Send(Event::Kind::Char, 0, 0, false, 0, 0x1B); continue; }
        if (places().size() != before + 1) continue;            // one button became two
        const std::vector<Rect> now = places();
        for (size_t i = now.size(); i-- > 0;) { tap(now[i]); r.S = settings; if (done()) return true; }
    }
    return false;
}
static constexpr int kSwitchParts = 7;
static void Switches(int part)
{
    Rig r;
    r.S.Port.LimitOn = false;
    r.S.Glyph.Seq.Steps.resize(1);
    using Kind = flash::Wish::Kind;
    if (part == 0) {
    r.Size(420, 1100);
    CHECK(Find(r, [&] { return r.Last.Flash && r.Last.Flash->What == Kind::Torch; }));
    r.M.TorchOn = true;
    CHECK(Find(r, [&] { return r.Last.Flash && r.Last.Flash->What == Kind::Off; }));
    CHECK(Find(r, [&] { return r.Last.Hz == 60; }) && Find(r, [&] { return r.Last.Hz == 90; }) && !Find(r, [&] { return r.Last.Hz == 120; }));     // 120 is on
    r.M.Display.Rates = {60};
    CHECK(!Find(r, [&] { return r.Last.Hz == 90; }));
    CHECK(Find(r, [&] { return r.S.Port.LimitOn; }) && r.Last.Port);
    CHECK(Find(r, [&] { return !r.S.Glyph.On; }) && Find(r, [&] { return !r.S.Haptics.Enabled; }));
    r.S.Haptics.Enabled = true;
    CHECK(Find(r, [&] { return r.S.Haptics.Music.On; }));
    CHECK(Find(r, [&] { return r.Last.SwitchSim && *r.Last.SwitchSim == 1; }));
    r.M.CellularSwitching = true;
    CHECK(!Find(r, [&] { return r.Last.SwitchSim.has_value(); }));
    r.M.CellularSwitching = false;
    r.M.Cellular.SlotStates[1] = sys::SimSlotState::Empty;
    CHECK(!Find(r, [&] { return r.Last.SwitchSim.has_value(); }));
    } else if (part <= 2) {
        const int tab = part == 1 ? static_cast<int>(kDashboard) : static_cast<int>(kPower);
    // Battery share: on only without a charger, off always.
    for (const ULONG why : std::initializer_list<ULONG>{EPIPORT_REVERSE_NONE, EPIPORT_REVERSE_LOW_BATTERY, EPIPORT_REVERSE_USB, EPIPORT_REVERSE_WIRELESS}) {
        r.V.Open(tab);
        r.Size(420, tab == kPower ? 4200.0f : 1100.0f);
        r.Draw();
        CHECK(!Find(r, [&] { return r.S.Port.Reverse; }));                  // the charger is still connected
        Unplug(&r.M);
        r.M.Port.Status.ReverseBlocker = why;
        r.S.Port.Reverse = false;
        r.M.TorchOn = true;
        CHECK(!Find(r, [&] { return r.S.Port.Reverse; }));
        r.M.TorchOn = false;
        CHECK(Find(r, [&] { return r.S.Port.Reverse; }) == (why == 0 || why == EPIPORT_REVERSE_LOW_BATTERY));
        r.S.Port.Reverse = true;
        r.Draw();
        CHECK(Find(r, [&] { return !r.S.Port.Reverse; }) && r.Last.Port);
        const int page = r.V.CurrentTab();                                  // and no light with it
        r.S.Port.Reverse = true;
        for (const int other : {static_cast<int>(kDashboard), static_cast<int>(kCamera)}) {
            r.V.Open(other);
            r.Send(Event::Kind::None);
            CHECK(!Find(r, [&] { return r.Last.Flash.has_value(); }));
            r.M.TorchOn = true;                                             // off always works
            CHECK(Find(r, [&] { return r.Last.Flash && r.Last.Flash->What == Kind::Off; }));
            r.M.TorchOn = false;
        }
        r.V.Open(page);
        r.S.Port.Reverse = false;
        r.M.Port.Status.Flags = EPIPORT_FLAG_ONLINE | EPIPORT_FLAG_EPIPMIC;
    }
    } else if (part == 3) {
        r.Size(420, 4200);
    r.V.Open(kPower);
    r.S.Port = {};
    r.Draw();
    CHECK(Find(r, [&] { return r.S.Port.Limit == 90 && r.S.Port.LimitOn; }) && Find(r, [&] { return r.S.Port.CurrentOn; }) && Find(r, [&] { return r.S.Port.Bypass; }));
    for (const port::Role role : {port::Role::Auto, port::Role::Host, port::Role::Device}) CHECK(Find(r, [&] { return r.S.Port.Usb == role; }) && r.Last.Port);

    } else if (part == 5) {
        r.Size(420, 1100);
        CHECK(Find(r, [&] { return r.V.CurrentTab() == kDiagnostics && !r.Last.Changed; }));
        // Not the tab, but the card on the dashboard.
        r.V.Open(kDashboard);
        r.Send(Event::Kind::None);
        bool jumped = false;
        for (float y = 300; y < 1095 && !jumped; y += 10) { r.V.Open(kDashboard); r.Tap(60, y); jumped = r.V.CurrentTab() == kDiagnostics; }
        CHECK(jumped);
        r.Size(420, 4600);
        r.Draw();
        CHECK(Find(r, [&] { return r.Last.Diagnose; }) && Find(r, [&] { return r.Last.Copy.find(L"EpiPort 1.0.0.7") != std::wstring::npos && r.Last.Copy.find(L"SpacewarFpWbdi 1.0.0.3") != std::wstring::npos && r.Last.Copy.find(L"EpiI2c 1.0.0.7") != std::wstring::npos && r.Last.Copy.find(L"EpiIpa 1.0.0.12") != std::wstring::npos && r.Last.Copy.find(L"EpiMbb 1.0.0.26") != std::wstring::npos && r.Last.Copy.find(L"EpiRmtfsMem 1.0.0.3") != std::wstring::npos && r.Last.Copy.find(L"EpiUfsGuard") != std::wstring::npos && r.Last.Copy.find(L"DisableDeleteNotify") != std::wstring::npos && r.Last.Copy.find(L"HiberbootEnabled") != std::wstring::npos && r.Last.Copy.find(L"SoftBank") == std::wstring::npos && r.Last.Copy.find(L"44020") == std::wstring::npos; }) && !Find(r, [&] { return r.Last.ClearGuard; }));
        r.M.Platform.AutoGuard = 1;
        r.M.Elevated = false;
        CHECK(Find(r, [&] { return r.Last.ClearGuard; }, true));            // non-elevated triggers UAC automatically
        r.M.Platform.UptimeSeconds = 30;                                    // non-elevated with unknown state: never locked out
        CHECK(Find(r, [&] { return r.Last.ClearGuard; }, true));
        r.M.Diagnosing = true;                                              // disabled while check/UAC is in progress
        CHECK(!Find(r, [&] { return r.Last.ClearGuard; }, true));
        r.M.Diagnosing = false;
        r.M.Elevated = true;
        CHECK(Find(r, [&] { return r.Last.ClearGuard; }, true));            // backwards: the DWM button above moves the page
        r.M.Platform.SensorRpcState = EpiRpcAutoBlocked;
        CHECK(Find(r, [&] { return r.Last.ClearGuard; }, true));
        r.M.Elevated = false;
        CHECK(Find(r, [&] { return r.Last.ClearGuard; }, true));
        r.M.Elevated = true;
        r.M.Platform.AutoGuard = 0;
        r.M.Platform.SensorRpcState = EpiRpcStopped;                        // stopped even with AutoGuard == 0: enabled immediately
        CHECK(Find(r, [&] { return r.Last.ClearGuard; }, true));
        r.M.Platform.AutoGuard = 1;
        r.M.Platform.SensorRpcState = EpiRpcListening;                      // running startup guard: disabled until kGuardSeconds
        CHECK(!Find(r, [&] { return r.Last.ClearGuard; }, true));
        r.M.Platform.UptimeSeconds = kGuardSeconds;
        CHECK(Find(r, [&] { return r.Last.ClearGuard; }, true));
        r.M.Platform.AutoGuard = 0;                                         // healthy listening: button hidden
        CHECK(!Find(r, [&] { return r.Last.ClearGuard; }, true));
        CHECK(Restarts(kDiagnostics));
    } else if (part == 4) {
    r.V.Open(kGlyph);
    r.Size(420, 1900);
    r.Draw();
    r.S.Glyph.On = false;
    for (int mode = 0; mode < static_cast<int>(led::Mode::Count); ++mode) CHECK(Find(r, [&] { return r.S.Glyph.On && r.S.Glyph.ActiveMode == static_cast<led::Mode>(mode); }));
    r.V.Open(kHaptics);
    r.Size(420, 2600);
    r.Draw();
    CHECK(Find(r, [&] { return r.Last.Play && r.Last.Play->Effect == EPIHAP_EFFECT_CLICK; }));
    r.V.Open(kCamera);
    r.Size(420, 1300);
    r.Draw();
    r.M.TorchOn = false;
    CHECK(Find(r, [&] { return r.Last.Flash && r.Last.Flash->What == Kind::Strobe; }) && Find(r, [&] { return r.Last.Flash && r.Last.Flash->What == Kind::Torch; }));
    CHECK(Find(r, [&] { return r.S.Flash.Ma == 300; }) && Find(r, [&] { return r.Last.OpenCamera; }));
    r.M.Flash.RestUntil = 1e9;
    CHECK(!Find(r, [&] { return r.Last.Flash && r.Last.Flash->What == Kind::Strobe; }));
    } else {
    r.V.Open(kSystem);
    r.Size(420, 3200);
    r.S.App.Language = 1;
    r.Draw();
    CHECK(Find(r, [&] { return r.S.App.Language == 2; }) && !Find(r, [&] { return r.Last.DropLegacy; }));
    r.M.Legacy = 1;
    CHECK(Find(r, [&] { return r.Last.DropLegacy; }) && Find(r, [&] { return r.Last.AutoStart && !*r.Last.AutoStart; }) && Find(r, [&] { return r.Last.Hide; }) && Find(r, [&] { return r.Last.Exit; }));
    CHECK(Find(r, [&] { return r.Last.OpenDisplay; }) && Find(r, [&] { return r.Last.OpenSignIn; }) && Find(r, [&] { return r.Last.OpenCellular; }) && !Find(r, [&] { return r.Last.Rotation.has_value(); }));
    CHECK(Find(r, [&] { return r.Last.SwitchSim && *r.Last.SwitchSim == 1; }));
    CHECK(Find(r, [&] { return r.Last.RefreshUfs; }) && !Find(r, [&] { return r.Last.QueryUfsElevated; }));
    r.M.Ufs.LiveStatsOk = false; r.M.Ufs.LiveNeedsAdmin = true;
    CHECK(Find(r, [&] { return r.Last.QueryUfsElevated; }));
    r.M.Elevated = true;
    CHECK(Find(r, [&] { return r.Last.RefreshUfs; }));
    CHECK(Find(r, [&] { return r.Last.Rotation && !*r.Last.Rotation; }));
    // It takes two buttons: the first one only asks.
    CHECK(Restarts(kSystem));
    }
}

// The tabs of a narrow window: a finger moves the row without pressing, and all pages can be reached.
static void TabBar()
{
    Rig r;
    r.S.App.Language = 1;
    r.Size(340, 740);
    r.Draw();
    const float y = View::kHeader + 25;
    r.Send(Event::Kind::Down, 300, y, true);
    for (int i = 1; i <= 10; ++i) r.Send(Event::Kind::Move, 300 - 25.0f * static_cast<float>(i), y, true);
    r.Send(Event::Kind::Up, 50, y, true);
    CHECK(r.V.CurrentTab() == kDashboard);                          // all seven are there without scrolling
    r.Tap(320, y);
    CHECK(r.V.CurrentTab() == kSystem);
    for (const float w : {340.0f, 420.0f, 960.0f}) for (int tab = 0; tab < kTabs; ++tab) {
        r.Size(w, 740);
        bool found = false;
        for (float x = 12; x < std::min(w, View::Wide(w, 740) ? View::kRail : w) && !found; x += 10) for (float ty = 60; ty < (View::Wide(w, 740) ? 400.0f : 90.0f) && !found; ty += 12) { r.Tap(x, ty); found = r.V.CurrentTab() == tab; }
        CHECK(found);
    }
}

static constexpr int kParts = kPageParts + 7 + kSwitchParts;
static void Part(int part, const std::wstring& directory)
{
    const int rest = part - kPageParts;
    if (rest < 0) Pages(part / 2, part % 2 == 0, directory);
    else if (rest < 6) States(rest % 2 + 1, rest / 2);
    else if (rest == 6) TabBar();
    else Switches(rest - 7);
    CHECK(Rig::Bad == 0);
}

// The long ones first, so that nobody waits for the last one.
static int Order(int i)
{
    const int first = 2 * kTabs;                // from the special cases to the states
    return (first + i) % kParts;
}

int wmain(int argc, wchar_t** argv)
{
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
    if (argc > 2 && wcscmp(argv[1], L"--part") == 0) {
        Part(_wtoi(argv[2]), argc > 3 ? argv[3] : L"");
        return 0;
    }
    // At most as many at a time as leave the PC usable.
    const unsigned most = std::clamp(std::thread::hardware_concurrency() * 2 / 3, 1u, 8u);
    std::vector<HANDLE> running;
    std::vector<ULONGLONG> started;
    std::vector<int> numbers;
    int next = 0, failed = 0;
    while (next < kParts || !running.empty()) {
        if (next < kParts && running.size() < most) {
            std::wstring line = L"\"" + ui::ProgramPath() + L"\" --part " + std::to_wstring(Order(next++)) + (argc > 1 ? L" \"" + std::wstring(argv[1]) + L"\"" : L"");
            STARTUPINFOW start = {sizeof(start)};
            PROCESS_INFORMATION process = {};
            CHECK(CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &start, &process));
            CloseHandle(process.hThread);
            running.push_back(process.hProcess);
            started.push_back(GetTickCount64());
            numbers.push_back(Order(next - 1));
            continue;
        }
        const DWORD ended = WaitForMultipleObjects(static_cast<DWORD>(running.size()), running.data(), FALSE, 120000);
        CHECK(ended < running.size());
        DWORD code = 1;
        GetExitCodeProcess(running[ended], &code);
        failed += code != 0;
        if (GetTickCount64() - started[ended] > 9000) printf("part %d took %llu ms\n", numbers[ended], GetTickCount64() - started[ended]);
        CloseHandle(running[ended]);
        started.erase(started.begin() + static_cast<ptrdiff_t>(ended));
        numbers.erase(numbers.begin() + static_cast<ptrdiff_t>(ended));
        running.erase(running.begin() + static_cast<ptrdiff_t>(ended));
    }
    CHECK(failed == 0);
    printf("ui_test: all %d parts passed\n", kParts);
    return 0;
}
