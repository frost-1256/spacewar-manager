// SPDX-License-Identifier: MIT
//
// SpacewarManager.exe: the window, the notification area, and the way between the pages and the threads.
//   --minimized, --tray  start in the notification area
//   --software   draw without the GPU
//   --tab N      open page N, 0 to 6
//   --data DIR   keep settings.json and history.dat there, not in %LOCALAPPDATA%\SpacewarManager.
//                Autostart then goes to a private registry file in DIR, never to HKCU
//   --autostart on|off   start with Windows; changes only that and opens no window.
//                Exit code 0: done, 1: refused, 2: wrong usage
//   --reset-sensor-guard  clear EpiSensorRpc AutoGuard and start it; opens no window.
//                Exit code encodes GuardOutcome (0: ok, non-zero: tagged failure)
//   --query-ufs PATH      write live Layer 2/3 UFS status JSON snapshot to PATH; opens no window.
#include "app/view.hxx"
#include "app/workers.hxx"
#include "app/files.hxx"
#include "app/proximity_bridge.hxx"
#include "haptics/raw_input.hxx"
#include <dwmapi.h>
#include <shobjidl.h>
#include <windowsx.h>

using namespace epi;
using namespace epi::app;
using Microsoft::WRL::ComPtr;
using ui::Event;

namespace {

constexpr wchar_t kClassName[] = L"SpacewarManagerWindow", kName[] = L"Spacewar Manager", kMutex[] = L"Local\\SpacewarManager_SingleInstance";
constexpr UINT WM_TRAY = WM_APP + 1, WM_SHOW_AGAIN = WM_APP + 2, WM_FILE = WM_APP + 3,
               WM_DRAWN = WM_APP + 4,           // answers with the number of pictures drawn without an error, for app_test.py
               WM_HIDE_TO_TRAY = WM_APP + 5,    // wParam 1: always, 0: only if the window is still minimized
               WM_STATE = WM_APP + 6,           // answers with kState bits, for app_test.py
               WM_NOTICE_TEST = WM_APP + 7,     // shows the notification of battery share, for app_test.py
               WM_NEWS = WM_APP + 8,            // a thread has something new
               WM_RESIZES = WM_APP + 9;         // answers with the number of render-target Resize() calls, for app_test.py
constexpr LRESULT kStateHidden = 1, kStateIcon = 2, kStateAutostart = 4, kStateLimit = 8, kStateTimer = 16, kStateAudio = 32;
constexpr UINT_PTR kFrameTimer = 1, kSaveTimer = 2, kTrayTimer = 3;
constexpr UINT kMenuOpen = 100, kMenuTorch = 101, kMenuShareOff = 102, kMenuExit = 103, kMenuRate = 110, kMenuSim1 = 120, kMenuSim2 = 121;

ui::Autostart MakeAutostart(const std::wstring& data) { return ui::Autostart(ui::ProgramPath(), data.empty() ? std::wstring() : data + L"\\autostart.hive"); }

class App {
public:
    int Run(HINSTANCE instance, bool tray, bool software, int tab, const std::wstring& data)
    {
        instance_ = instance;
        software_ = software;
        view_.SystemJapanese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
        view_.Open(tab);
        folder_ = data.empty() ? DataFolder() : data;
        autostart_ = MakeAutostart(data);
        model_.AutoStart = autostart_.Enabled();
        model_.Elevated = sys::Elevated();
        std::string text, history;
        const bool known = ReadFileText(folder_ + L"\\settings.json", &text) && LoadJson(text, &settings_);
        (void)ReadFileText(folder_ + L"\\history.dat", &history);
        saved_ = settings_.Port;

        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf())) ||
            FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write_.GetAddressOf())))) return 1;
        gui_.Write = write_.Get();
        EnableMouseInPointer(TRUE);

        WNDCLASSEXW windowClass = {sizeof(windowClass)};
        windowClass.lpfnWndProc = Procedure;
        windowClass.hInstance = instance;
        windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = kClassName;
        if (!RegisterClassExW(&windowClass)) return 1;
        taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");

        RECT work = {};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const float scale = static_cast<float>(GetDpiForSystem()) / 96;
        const int workWidth = work.right - work.left, workHeight = work.bottom - work.top;
        const int width = std::min(workWidth, static_cast<int>(1040 * scale)), height = std::min(workHeight, static_cast<int>(780 * scale));
        window_ = CreateWindowExW(0, kClassName, kName, WS_OVERLAPPEDWINDOW, work.left + (workWidth - width) / 2, work.top + (workHeight - height) / 2, width, height, nullptr, nullptr, instance, this);
        if (!window_) return 1;
        const BOOL dark = TRUE;
        const COLORREF black = 0;
        (void)DwmSetWindowAttribute(window_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        (void)DwmSetWindowAttribute(window_, 35 /* DWMWA_CAPTION_COLOR */, &black, sizeof(black));

        port_.Device.Link.SetWindow(window_);
        glyph_.Device.Link.SetWindow(window_);
        haptics_.Device.Link.SetWindow(window_);
        flash_.Device.Link.SetWindow(window_);
        touch_.Device.Link.SetWindow(window_);
        port_.Prepare(settings_.Port, settings_.App.Apply, history);
        settings_.Port.Bypass = settings_.Port.Reverse = false;
        glyph_.Prepare(settings_.Glyph, !known);
        touch_.Prepare(settings_.Touch.DoubleTapToWake, settings_.Touch.ProximityPocketGuard);
        system_.Prepare(window_, autostart_);
        powerNotify_ = RegisterPowerSettingNotification(window_, &kGuidConsoleDisplayState, DEVICE_NOTIFY_WINDOW_HANDLE);
        Apply();
        // Many news at once are one message.
        const std::function<void()> news = [this] { if (!posted_.exchange(true)) PostMessageW(window_, WM_NEWS, 0, 0); };
        port_.Start(news);
        glyph_.Start(news);
        haptics_.Start(news);
        flash_.Start(news);
        touch_.Start(news);
        system_.Start(news);
        AddTrayIcon();
        firstShow_ = width >= workWidth || height >= workHeight ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        if (tray) Hide();
        else { ShowWindow(window_, firstShow_ == SW_SHOWMAXIMIZED ? SW_SHOWMAXIMIZED : SW_SHOWDEFAULT); firstShow_ = 0; }
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        Shutdown();
        return 0;
    }

private:
    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams));
        App* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        return app ? app->Handle(window, message, wParam, lParam) : DefWindowProcW(window, message, wParam, lParam);
    }
    bool Japanese() const { return view_.Japanese(settings_); }
    const wchar_t* L(const wchar_t* english, const wchar_t* japanese) const { return Japanese() ? japanese : english; }
    float Scale() const { return static_cast<float>(GetDpiForWindow(window_)) / 96; }

    LRESULT Handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == taskbarCreated_ && taskbarCreated_ != 0) { AddTrayIcon(); return 0; }
        switch (message) {
        case WM_PAINT: {
            PAINTSTRUCT paint;
            BeginPaint(window, &paint);
            Paint();
            EndPaint(window, &paint);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_SHOWWINDOW: if (wParam) SetVisible(true); break;
        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED) {
                // Hiding right here would race with the animation of the shell.
                resizePending_ = false;
                SetVisible(false);
                if (settings_.App.Tray) PostMessageW(window, WM_HIDE_TO_TRAY, 0, 0);
                return 0;
            }
            SetVisible(IsWindowVisible(window) != FALSE);
            if (const UINT32 width = LOWORD(lParam), height = HIWORD(lParam); width > 0 && height > 0) {
                pendingWidth_ = width;
                pendingHeight_ = height;
                resizePending_ = true;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case WM_EXITSIZEMOVE:
            if (resizePending_) InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED: {
            const RECT* r = reinterpret_cast<const RECT*>(lParam);
            DropTarget();
            SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_DISPLAYCHANGE: if (visible_) system_.Scan(); break;
        case WM_GETMINMAXINFO: {
            const float scale = static_cast<float>(GetDpiForWindow(window)) / 96;
            reinterpret_cast<MINMAXINFO*>(lParam)->ptMinTrackSize = {static_cast<LONG>(360 * scale), static_cast<LONG>(420 * scale)};
            return 0;
        }
        case WM_TIMER:
            if (wParam == kFrameTimer) { ReadThreads(); InvalidateRect(window, nullptr, FALSE); }
            if (wParam == kTrayTimer) AddTrayIcon();
            if (wParam == kSaveTimer) { KillTimer(window, kSaveTimer); SaveSettings(); }
            return 0;
        case WM_NEWS:
            posted_ = false;                    // before reading, so that nothing gets lost
            if (finished_) return 0;
            ReadThreads();
            if (visible_) InvalidateRect(window, nullptr, FALSE);
            return 0;

        case WM_POINTERDOWN: SetFocus(window); Pointer(Event::Kind::Down, wParam, lParam); return 0;
        case WM_POINTERUPDATE: Pointer(Event::Kind::Move, wParam, lParam); return 0;
        case WM_POINTERUP: Pointer(IS_POINTER_CANCELED_WPARAM(wParam) ? Event::Kind::Cancel : Event::Kind::Up, wParam, lParam); return 0;
        case WM_POINTERCAPTURECHANGED: Pointer(Event::Kind::Cancel, wParam, lParam); return 0;
        case WM_POINTERLEAVE: if (!pressed_) { Event e; e.What = Event::Kind::Move; e.X = e.Y = -1e6f; Input(e); } break;
        case WM_POINTERWHEEL: Pointer(Event::Kind::Wheel, wParam, lParam); return 0;
        case WM_KEYDOWN:
            if (wParam >= VK_PRIOR && wParam <= VK_DOWN) { Event e; e.What = Event::Kind::Key; e.Code = static_cast<uint32_t>(wParam); Input(e); return 0; }
            break;
        case WM_CHAR: { Event e; e.What = Event::Kind::Char; e.Code = static_cast<uint32_t>(wParam); Input(e); return 0; }

        case WM_INPUT: {
            const std::optional<motor::Hit> hit = input_.Read(reinterpret_cast<HRAWINPUT>(lParam), settings_.Haptics, Now());
            // On the pads of the haptics page only the pad itself is felt.
            const bool pads = visible_ && view_.CurrentTab() == kHaptics && GetForegroundWindow() == window;
            if (hit && !pads) haptics_.Play(*hit);
            break;                              // DefWindowProc() frees it
        }
        case WM_INPUT_DEVICE_CHANGE: if (wParam == GIDC_REMOVAL) input_.Forget(reinterpret_cast<HANDLE>(lParam)); return 0;

        case WM_TRAY:
            switch (LOWORD(lParam)) {
            case NIN_SELECT: case NIN_KEYSELECT: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: Show(); break;
            case WM_CONTEXTMENU: case WM_RBUTTONUP: Menu(trayVersion4_ ? POINT{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)} : POINT{}); break;
            default: break;
            }
            return 0;
        case WM_CLOSE:                          // X. Quit goes straight to DestroyWindow()
            if (!settings_.App.Tray) break;
            Hide();
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) != SC_MINIMIZE || !settings_.App.Tray) break;
            Hide();
            return 0;
        case WM_HIDE_TO_TRAY: if (wParam != 0 || IsIconic(window)) Hide(); return 0;
        case WM_NOTICE_TEST: Notify({port::Notice::Kind::ShareOn, 0}); return 0;
        case WM_STATE: return (visible_ ? 0 : kStateHidden) | (inTray_ ? kStateIcon : 0) | (autostart_.Enabled() ? kStateAutostart : 0) | (settings_.Port.LimitOn ? kStateLimit : 0) | (ticking_ ? kStateTimer : 0) | (audio_.Capturing() ? kStateAudio : 0);
        case WM_ACTIVATE: if (LOWORD(wParam) != WA_INACTIVE) ReadAutostart(); break;    // Windows may have changed it
        case WM_SHOW_AGAIN: Show(); return 1;
        case WM_DRAWN: return drawn_;
        case WM_RESIZES: return resizes_;
        case WM_FILE: Dialog(static_cast<FileDialog>(wParam)); return 0;
        case WM_COMMAND: Command(LOWORD(wParam)); return 0;
        case WM_DEVICECHANGE: Devices(wParam, reinterpret_cast<const DEV_BROADCAST_HDR*>(lParam)); return TRUE;
        case WM_POWERBROADCAST:
            if (wParam == PBT_APMSUSPEND) {
                displayOff_ = true;
                UpdateAudio();
                UpdateProximityBridge();
            } else if (wParam == PBT_POWERSETTINGCHANGE && lParam != 0) {
                const auto* pbs = reinterpret_cast<const POWERBROADCAST_SETTING*>(lParam);
                if (IsEqualGUID(pbs->PowerSetting, kGuidConsoleDisplayState) && pbs->DataLength >= sizeof(DWORD)) {
                    const DWORD state = *reinterpret_cast<const DWORD*>(pbs->Data);
                    displayOff_ = (state == 0);
                    UpdateAudio();
                    UpdateProximityBridge();
                }
            }
            return TRUE;
        case WM_ENDSESSION: if (wParam) Shutdown(); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
    void Devices(WPARAM what, const DEV_BROADCAST_HDR* header)
    {
        if (what == DBT_DEVNODES_CHANGED) {
            port_.Retry();
            glyph_.Retry();
            haptics_.Retry();
            flash_.Retry();
            touch_.Retry();
            if (visible_) system_.Scan();
            return;
        }
        if ((what != DBT_DEVICEQUERYREMOVE && what != DBT_DEVICEREMOVEPENDING && what != DBT_DEVICEREMOVECOMPLETE) || !header || header->dbch_devicetype != DBT_DEVTYP_HANDLE) return;
        const HANDLE handle = reinterpret_cast<const DEV_BROADCAST_HANDLE*>(header)->dbch_handle;
        for (ui::DeviceLink* link : {&port_.Device.Link, &glyph_.Device.Link, &haptics_.Device.Link, &flash_.Device.Link, &touch_.Device.Link}) link->OnRemove(handle);
    }

    // --- Drawing --------------------------------------------------------------------------
    void DropTarget()
    {
        gui_.ForgetTarget();
        target_.Reset();
        resizePending_ = false;
    }
    void Paint()
    {
        RECT client;
        GetClientRect(window_, &client);
        if (!visible_ || client.right <= 0 || client.bottom <= 0) return;
        const UINT32 width = static_cast<UINT32>(client.right), height = static_cast<UINT32>(client.bottom);
        const float dpi = static_cast<float>(GetDpiForWindow(window_));
        if (target_) {
            if (resizePending_ && (pendingWidth_ != width || pendingHeight_ != height)) {
                pendingWidth_ = width;
                pendingHeight_ = height;
            }
            const UINT32 targetWidth = resizePending_ && pendingWidth_ > 0 ? pendingWidth_ : width;
            const UINT32 targetHeight = resizePending_ && pendingHeight_ > 0 ? pendingHeight_ : height;
            const D2D1_SIZE_U current = target_->GetPixelSize();
            if (resizePending_ || current.width != targetWidth || current.height != targetHeight) {
                resizePending_ = false;
                if (current.width != targetWidth || current.height != targetHeight) {
                    const HRESULT hr = target_->Resize(D2D1::SizeU(targetWidth, targetHeight));
                    ++resizes_;
                    if (FAILED(hr)) {
                        DropTarget();
                        if (hr != D2DERR_RECREATE_TARGET && ++drawFailures_ >= 3) software_ = true;
                    }
                }
            }
        }
        if (!target_) {
            resizePending_ = false;
            pendingWidth_ = width;
            pendingHeight_ = height;
            const auto size = D2D1::SizeU(width, height);
            const auto create = [&](D2D1_RENDER_TARGET_TYPE type) {
                return d2d_->CreateHwndRenderTarget(D2D1::RenderTargetProperties(type, D2D1::PixelFormat(), dpi, dpi), D2D1::HwndRenderTargetProperties(window_, size), &target_);
            };
            if (FAILED(create(software_ ? D2D1_RENDER_TARGET_TYPE_SOFTWARE : D2D1_RENDER_TARGET_TYPE_DEFAULT))) {
                software_ = true;
                if (FAILED(create(D2D1_RENDER_TARGET_TYPE_SOFTWARE))) return;
            }
        }
        target_->BeginDraw();
        RunView(target_.Get(), {});
        if (FAILED(target_->EndDraw())) {
            DropTarget();
            // A graphics driver that fails again and again: go on without it.
            if (++drawFailures_ >= 3) software_ = true;
            InvalidateRect(window_, nullptr, FALSE);
        } else {
            drawFailures_ = 0;
            ++drawn_;
        }
        UpdateTimer();
    }
    void RunView(ID2D1RenderTarget* target, const Event& event)
    {
        RECT client;
        GetClientRect(window_, &client);
        const float scale = Scale();
        const int tab = view_.CurrentTab();
        const Requests r = view_.Run(gui_, target, event, Now(), WallTime(), static_cast<float>(client.right) / scale, static_cast<float>(client.bottom) / scale, &settings_, model_);
        if (view_.CurrentTab() != tab) UpdateWatch();
        if (r.Port) SendPort();
        if (r.Changed) SettingsChanged();
        if (r.Transport) { glyph_.Transport(r.Playing, r.Step); model_.Glyph = glyph_.Read(&settings_.Glyph); }
        if (r.Flash) SendFlash(*r.Flash);
        if (r.Play) haptics_.Play(*r.Play);
        if (r.Hz) SendRate(r.Hz);
        if (r.Rotation) system_.SetRotation(*r.Rotation);
        if (r.AutoStart) {
            const LSTATUS status = autostart_.Set(*r.AutoStart);
            ReadAutostart();
            model_.AutoStartFailed = status != ERROR_SUCCESS;
        }
        if (r.DropLegacy) { model_.AutoStartFailed = autostart_.RemoveLegacy() != ERROR_SUCCESS; system_.Scan(); }
        if (r.Rescan) { port_.Retry(); glyph_.Retry(); haptics_.Retry(); flash_.Retry(); touch_.Retry(); system_.Scan(); }
        if (r.Diagnose) { port_.Retry(); glyph_.Retry(); haptics_.Retry(); flash_.Retry(); Diagnose(false); }
        if (r.ClearGuard) Diagnose(true);
        if (!r.Copy.empty()) model_.Copied = CopyText(r.Copy) ? 1 : -1;
        if (r.OpenCamera) (void)sys::Launch(window_, L"microsoft.windows.camera:");
        if (r.OpenDisplay) (void)sys::Launch(window_, L"ms-settings:display");
        if (r.OpenSignIn) (void)sys::Launch(window_, L"ms-settings:signinoptions");
        if (r.OpenCellular) (void)sys::Launch(window_, L"ms-settings:network-cellular");
        if (r.SwitchSim) SendSimSwitch(*r.SwitchSim);
        if (r.RefreshUfs) system_.RefreshUfs();
        if (r.QueryUfsElevated) { model_.UfsQuerying = true; model_.UfsQuery = {}; ufsQuerySent_ = system_.QueryUfsElevated(); }
        if (r.RestartDwm) { SaveSettings(); model_.DwmFailed = !sys::RestartDwm(window_); }
        // These open windows of their own, not in the middle of an input message.
        if (r.Dialog != FileDialog::None) PostMessageW(window_, WM_FILE, static_cast<WPARAM>(r.Dialog), 0);
        if (r.Hide) PostMessageW(window_, WM_HIDE_TO_TRAY, 1, 0);
        if (r.Exit) PostMessageW(window_, WM_COMMAND, kMenuExit, 0);
    }
    void Input(const Event& event)
    {
        RunView(nullptr, event);
        InvalidateRect(window_, nullptr, FALSE);
    }
    void Pointer(Event::Kind kind, WPARAM wParam, LPARAM lParam)
    {
        const UINT32 id = GET_POINTERID_WPARAM(wParam);
        if (kind == Event::Kind::Down) { if (pressed_) return; pressed_ = true; pointer_ = id; }    // one finger at a time
        else if (pressed_ && id != pointer_ && kind != Event::Kind::Wheel) return;
        else if (!pressed_ && (kind == Event::Kind::Up || kind == Event::Kind::Cancel)) return;
        POINTER_INPUT_TYPE type = PT_MOUSE;
        (void)GetPointerType(id, &type);
        if (kind == Event::Kind::Move && !pressed_ && type != PT_MOUSE) return;
        POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(window_, &point);
        Event e;
        e.What = kind;
        e.X = static_cast<float>(point.x) / Scale();
        e.Y = static_cast<float>(point.y) / Scale();
        e.Touch = type != PT_MOUSE && type != PT_TOUCHPAD;
        if (kind == Event::Kind::Wheel) e.Delta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA;
        if (kind == Event::Kind::Up || kind == Event::Kind::Cancel) pressed_ = false;
        Input(e);
    }
    // A timer only while something moves on the page that is open.
    void UpdateTimer()
    {
        const bool wanted = visible_ && (gui_.WantsTicks() || view_.Moving(settings_, model_, Now()));
        if (wanted == ticking_) return;
        ticking_ = wanted;
        if (wanted) SetTimer(window_, kFrameTimer, USER_TIMER_MINIMUM + 6, nullptr);
        else KillTimer(window_, kFrameTimer);
    }
    void SetVisible(bool visible)
    {
        if (visible_ == visible) return;
        visible_ = visible;
        UpdateWatch();
        UpdateTimer();
        if (visible) system_.Scan();
        else DropTarget();
    }
    // The threads tell when they are done.
    void Diagnose(bool clearGuard)
    {
        model_.Diagnosing = true;
        model_.Copied = 0;
        diagnoseSent_ = system_.Diagnose(clearGuard);
    }
    bool CopyText(const std::wstring& text)
    {
        const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        void* const p = memory ? GlobalLock(memory) : nullptr;
        if (p) { memcpy(p, text.c_str(), bytes); GlobalUnlock(memory); }
        bool ok = false;
        if (p && OpenClipboard(window_)) {
            ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
            CloseClipboard();
        }
        if (!ok && memory) GlobalFree(memory);  // otherwise it belongs to Windows now
        return ok;
    }
    void UpdateWatch()
    {
        const int tab = view_.CurrentTab();
        const bool diagnose = visible_ && tab == kDiagnostics;
        glyph_.SetDiagnose(diagnose);
        if (diagnose && !diagnosing_) Diagnose(false);      // the page was opened
        diagnosing_ = diagnose;
        const auto watch = [&](int page) { return !visible_ ? Watch::Hidden : tab == page ? Watch::Page : Watch::Visible; };
        port_.SetWatch(watch(kPower));
        glyph_.SetWatch(watch(kGlyph));
        haptics_.SetWatch(watch(kHaptics));
        flash_.SetWatch(watch(kCamera));
        touch_.SetWatch(watch(kSystem));
        UpdateAudio();
    }

    // --- Threads --------------------------------------------------------------------------
    // Everything that follows from the settings.
    void Apply()
    {
        glyph_.Send(&settings_.Glyph);
        haptics_.Send(settings_.Haptics);
        touch_.SendConfig(settings_.Touch.DoubleTapToWake, settings_.Touch.ProximityPocketGuard);
        audio_.Configure(settings_.Haptics);
        ListenToInput();
        UpdateAudio();
        UpdateProximityBridge();
    }
    void UpdateProximityBridge()
    {
        const bool wanted = NeedProximitySubscription(displayOff_, settings_.Touch.DoubleTapToWake, settings_.Touch.ProximityPocketGuard);
        proximity_.SetActive(wanted);
    }
    // One capture for both, and none if nobody needs it (or while the display is off in standby).
    void UpdateAudio()
    {
        if (displayOff_) { audio_.Want(false, false); return; }
        const int tab = visible_ ? view_.CurrentTab() : -1;
        const bool lights = settings_.Glyph.On && settings_.Glyph.ActiveMode == led::Mode::Music && (model_.Glyph.Connected || tab == kGlyph);
        const bool motor = settings_.Haptics.Enabled && settings_.Haptics.Music.On && (model_.Haptics.Connected || tab == kHaptics);
        audio_.Want(lights, motor);
    }
    // Without the driver nothing listens to touches and keys.
    void ListenToInput()
    {
        motor::Settings s = settings_.Haptics;
        s.Enabled = s.Enabled && model_.Haptics.Connected;
        model_.InputFailed = !input_.Apply(window_, s);
    }
    void SettingsChanged()
    {
        Apply();
        SetTimer(window_, kSaveTimer, 1500, nullptr);
    }
    void SendPort()
    {
        // The switches do not offer this, but a tap can come faster than the news. The worker asks the drivers once more.
        const bool running = model_.Port.Connected && boost::ShareOn(model_.Port.Status);
        if (settings_.Port.Reverse && !running && ShareBlock(model_) != boost::Block::None) settings_.Port.Reverse = false;
        saved_ = settings_.Port;
        portSent_ = port_.Want(settings_.Port);
    }
    void SendFlash(const flash::Wish& wish)
    {
        if (wish.What != flash::Wish::Kind::Off && LightBlock(settings_, model_) != boost::Block::None) return;
        flashSent_ = flash_.Want(wish);
        model_.TorchOn = wish.What == flash::Wish::Kind::Torch;
    }
    void SendRate(int hz)
    {
        model_.WantedHz = hz;
        model_.RateError = DISP_CHANGE_SUCCESSFUL;
        rateSent_ = system_.SetRate(hz);
    }
    void SendSimSwitch(int slot)
    {
        if (!sys::CanSwitchSimSlot(model_.Cellular, slot, model_.CellularSwitching)) return;
        model_.CellularSwitching = true;
        model_.SimSwitch = {};
        simSwitchSent_ = system_.SwitchSim(slot);
    }
    void ReadThreads()
    {
        if (port_.Read(&model_.Port, &model_.History, &portSeen_)) {
            // The switches show what the driver has really set, as soon as it has answered to the last wish.
            const port::Snapshot& n = model_.Port;
            if (n.Connected && n.Polls != 0 && n.Handled == portSent_) settings_.Port = n.Now;
            const port::Notice notice = notifier_.Step(n);  // also while they are switched off, so that nothing old comes later
            if (notice.What != port::Notice::Kind::None && settings_.App.Notify) Notify(notice);
            UpdateTip();
            if (Now() - historySaved_ > 300) SaveHistory();
        }
        const bool hadGlyph = model_.Glyph.Connected, hadHaptics = model_.Haptics.Connected;
        model_.Glyph = glyph_.Read(&settings_.Glyph);
        model_.Haptics = haptics_.Read();
        model_.HapticsRefused = !model_.Haptics.Connected && haptics_.Device.Link.Refused();
        if (model_.Haptics.Connected != hadHaptics) ListenToInput();
        if (model_.Glyph.Connected != hadGlyph || model_.Haptics.Connected != hadHaptics) UpdateAudio();
        model_.Drums = audio_.Drums();
        if (audio_.Capturing()) model_.AudioText = AudioText();
        else model_.AudioText = L(L"Not listening", L"音声は取得していません");
        model_.Flash = flash_.Read();
        if (model_.Flash.Handled == flashSent_) model_.TorchOn = model_.Flash.Lit();
        model_.Touch = touch_.Read();
        const SystemWorker::Result r = system_.Read();
        model_.Devices = r.Devices;
        model_.Display = r.Display;
        model_.Rotation = r.Rotation;
        model_.RotationFailed = r.RotationFailed;
        model_.Legacy = r.Legacy;
        model_.Studios = r.Studios;
        model_.Scanned = r.Known;
        model_.Platform = r.Platform;
        model_.Guard = r.Guard;
        model_.Cellular = r.Cellular;
        model_.SimSwitch = r.SimSwitch;
        if (r.SimSwitchNumber == simSwitchSent_) model_.CellularSwitching = false;
        model_.Ufs = r.Ufs;
        model_.UfsQuery = r.UfsQuery;
        if (r.UfsQueryNumber == ufsQuerySent_) model_.UfsQuerying = false;
        if (r.DiagnoseNumber == diagnoseSent_) model_.Diagnosing = false;
        if (r.RateNumber == rateSent_) { model_.WantedHz = 0; model_.RateError = r.RateError; }
    }
    std::wstring AudioText()
    {
        std::wstring name;
        HRESULT error = S_OK;
        switch (audio_.State(&name, &error)) {
        case ui::AudioState::Running: return name;
        case ui::AudioState::NoDevice: return L(L"No audio device. Trying again.", L"音声デバイスがありません。再試行しています。");
        case ui::AudioState::Failed: return Ui::Print(L(L"Audio error 0x%08lX", L"音声エラー 0x%08lX"), static_cast<unsigned long>(error));
        default: return L(L"Starting\u2026", L"開始しています\u2026");
        }
    }
    void ReadAutostart()
    {
        model_.AutoStart = autostart_.Enabled();
        model_.AutoStartFailed = false;
        InvalidateRect(window_, nullptr, FALSE);
    }

    // --- Files ----------------------------------------------------------------------------
    void SaveSettings()
    {
        if (folder_.empty()) return;
        Settings toSave = settings_;            // not what the driver refused, or another program has set
        toSave.Port = saved_;
        (void)WriteFileText(folder_ + L"\\settings.json", SaveJson(toSave));
    }
    void SaveHistory()
    {
        historySaved_ = Now();
        if (!folder_.empty()) (void)WriteFileText(folder_ + L"\\history.dat", port_.SaveHistory());
    }
    void Dialog(FileDialog kind)
    {
        const bool save = kind == FileDialog::SavePreset || kind == FileDialog::SaveSequence;
        const led::Part part = kind == FileDialog::SaveSequence || kind == FileDialog::LoadSequence ? led::Part::Sequence : led::Part::Preset;
        ComPtr<IFileDialog> dialog;
        if (FAILED(save ? CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog)) : CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog)))) return;
        const COMDLG_FILTERSPEC filter = {L"JSON", L"*.json"};
        (void)dialog->SetFileTypes(1, &filter);
        (void)dialog->SetDefaultExtension(L"json");
        const std::wstring presets = folder_ + L"\\presets";
        CreateDirectoryW(presets.c_str(), nullptr);
        ComPtr<IShellItem> start, chosen;
        if (SUCCEEDED(SHCreateItemFromParsingName(presets.c_str(), nullptr, IID_PPV_ARGS(&start)))) (void)dialog->SetDefaultFolder(start.Get());
        if (save) (void)dialog->SetFileName(part == led::Part::Sequence ? L"sequence.json" : L"preset.json");
        PWSTR path = nullptr;
        if (FAILED(dialog->Show(window_)) || FAILED(dialog->GetResult(&chosen)) || FAILED(chosen->GetDisplayName(SIGDN_FILESYSPATH, &path))) return;
        const std::wstring file = path;
        CoTaskMemFree(path);
        bool ok = false;
        if (save) ok = WriteFileText(file, led::SaveJson(settings_.Glyph, part));
        else {
            std::string text;
            ok = ReadFileText(file, &text) && led::LoadJson(text, &settings_.Glyph, part);
            if (ok) { glyph_.Transport(false, 0); SettingsChanged(); }
        }
        model_.Message = std::wstring(ok ? save ? L(L"Saved: ", L"保存しました: ") : L(L"Loaded: ", L"読み込みました: ")
                                         : save ? L(L"Could not save: ", L"保存できませんでした: ") : L(L"Not a file for the lights: ", L"読み込めないファイルです: ")) + file.substr(file.find_last_of(L"\\/") + 1);
        InvalidateRect(window_, nullptr, FALSE);
    }

    // --- Notification area ----------------------------------------------------------------
    // One icon as long as the program runs, whether the window is open or not.
    NOTIFYICONDATAW Icon() const
    {
        NOTIFYICONDATAW icon = {sizeof(icon)};
        icon.hWnd = window_;
        icon.uID = 1;
        return icon;
    }
    void AddTrayIcon()
    {
        NOTIFYICONDATAW icon = Icon();
        icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
        icon.uCallbackMessage = WM_TRAY;
        icon.hIcon = static_cast<HICON>(LoadImageW(instance_, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        tip_ = Tip();
        wcsncpy_s(icon.szTip, tip_.c_str(), _TRUNCATE);
        // NIM_ADD fails while there is no taskbar yet, and also if the icon exists already, for example
        // because the shell was slow to answer the last time.
        inTray_ = Shell_NotifyIconW(NIM_ADD, &icon) || Shell_NotifyIconW(NIM_MODIFY, &icon);
        if (!inTray_) { SetTimer(window_, kTrayTimer, 1000, nullptr); return; }
        KillTimer(window_, kTrayTimer);
        icon.uVersion = NOTIFYICON_VERSION_4;
        trayVersion4_ = Shell_NotifyIconW(NIM_SETVERSION, &icon) != FALSE;
    }
    std::wstring Tip() { return std::wstring(kName) + L"\n" + view_.Summary(settings_, model_); }
    void UpdateTip()
    {
        if (!inTray_) return;
        const std::wstring tip = Tip();
        if (tip == tip_) return;
        tip_ = tip;
        NOTIFYICONDATAW icon = Icon();
        icon.uFlags = NIF_TIP | NIF_SHOWTIP;
        wcsncpy_s(icon.szTip, tip_.c_str(), _TRUNCATE);
        (void)Shell_NotifyIconW(NIM_MODIFY, &icon);
    }
    void Notify(const port::Notice& notice)
    {
        NOTIFYICONDATAW icon = Icon();
        icon.uFlags = NIF_INFO;
        icon.dwInfoFlags = NIIF_WARNING;
        wcsncpy_s(icon.szInfoTitle, port::NoticeTitle(notice, Japanese()).c_str(), _TRUNCATE);
        wcsncpy_s(icon.szInfo, port::NoticeText(notice, Japanese()).c_str(), _TRUNCATE);
        (void)Shell_NotifyIconW(NIM_MODIFY, &icon);
    }
    void Hide()
    {
        // A window that was never shown stays alone: the first ShowWindow() of a process can be
        // overruled by the way it was started.
        if (IsWindowVisible(window_)) ShowWindow(window_, SW_HIDE);
        SetVisible(false);
        KillTimer(window_, kSaveTimer);
        SaveSettings();
        SaveHistory();
    }
    void Show()
    {
        const int command = firstShow_ ? firstShow_ : IsIconic(window_) ? SW_RESTORE : SW_SHOW;
        firstShow_ = 0;
        ShowWindow(window_, command);
        if (!IsWindowVisible(window_)) ShowWindow(window_, command);    // the first one can be overruled
        if (!SetForegroundWindow(window_)) {
            // Not allowed to take the focus: at least come to the front.
            SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            SetWindowPos(window_, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        SetVisible(true);
        ReadAutostart();
    }
    void Menu(POINT at)
    {
        // One click can arrive as two messages. The second one comes while the menu is open.
        if (menuOpen_) return;
        if (at.x == 0 && at.y == 0) GetCursorPos(&at);
        const HMENU menu = CreatePopupMenu();
        if (!menu) return;
        ReadThreads();
        const sys::DisplayInfo display = sys::ReadDisplay(window_);     // it may have changed while the window was hidden
        const auto add = [&](UINT id, const std::wstring& text, bool on, bool usable) { AppendMenuW(menu, MF_STRING | (on ? MF_CHECKED : 0) | (usable ? 0 : MF_GRAYED), id, text.c_str()); };
        add(kMenuOpen, L(L"Open Spacewar Manager", L"Spacewar Manager を開く"), false, true);
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        add(0, view_.Summary(settings_, model_), false, false);
        add(kMenuTorch, model_.TorchOn ? L(L"Flashlight: switch off", L"ライトを消す") : L(L"Flashlight: switch on", L"ライトをつける"), model_.TorchOn, model_.TorchOn || LightBlock(settings_, model_) == boost::Block::None);
        for (int i = 0; i < 3; ++i) add(kMenuRate + static_cast<UINT>(i), std::to_wstring(sys::kRates[i]) + L" Hz", sys::SameRate(display.Hz, sys::kRates[i]), sys::RateFor(display.Rates, sys::kRates[i]) != 0);
        add(kMenuShareOff, L(L"Switch Battery Share off", L"バッテリーシェアを OFF にする"), false, settings_.Port.Reverse);
        if (model_.Cellular.Present && model_.Cellular.SlotCount >= 2) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            for (int i = 0; i < 2; ++i) {
                const bool active = model_.Cellular.CurrentSlot == i;
                std::wstring label = i == 0 ? L"SIM 1" : L"SIM 2";
                if (active && !model_.Cellular.ProviderName.empty()) label += L" \u00B7 " + model_.Cellular.ProviderName;
                const bool usable = model_.Cellular.SlotSwitchingSupported && !model_.CellularSwitching &&
                                    model_.Cellular.SlotStates[i] != sys::SimSlotState::Empty && !active;
                add(i == 0 ? kMenuSim1 : kMenuSim2, label, active, usable);
            }
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        add(kMenuExit, L(L"Quit", L"終了"), false, true);
        SetMenuDefaultItem(menu, kMenuOpen, FALSE);
        SetForegroundWindow(window_);           // otherwise the menu does not close by itself
        menuOpen_ = true;
        TrackPopupMenuEx(menu, TPM_RIGHTBUTTON, at.x, at.y, window_, nullptr);
        menuOpen_ = false;
        PostMessageW(window_, WM_NULL, 0, 0);
        DestroyMenu(menu);
    }
    void Command(UINT id)
    {
        if (id == kMenuOpen) Show();
        else if (id == kMenuExit) DestroyWindow(window_);
        else if (id == kMenuTorch) SendFlash({model_.TorchOn ? flash::Wish::Kind::Off : flash::Wish::Kind::Torch, settings_.Flash.Ma});
        else if (id == kMenuShareOff) { if (settings_.Port.Reverse) { settings_.Port.Reverse = false; SendPort(); } }
        else if (id == kMenuSim1) SendSimSwitch(0);
        else if (id == kMenuSim2) SendSimSwitch(1);
        else if (id >= kMenuRate && id < kMenuRate + std::size(sys::kRates)) SendRate(sys::kRates[id - kMenuRate]);
        InvalidateRect(window_, nullptr, FALSE);
    }
    void Shutdown()
    {
        if (finished_) return;
        finished_ = true;
        NOTIFYICONDATAW icon = Icon();
        if (inTray_) (void)Shell_NotifyIconW(NIM_DELETE, &icon);
        inTray_ = false;
        proximity_.Stop();
        if (powerNotify_) { UnregisterPowerSettingNotification(powerNotify_); powerNotify_ = nullptr; }
        audio_.Want(false, false);
        system_.Stop();
        touch_.Stop();
        flash_.Stop();                          // the light goes off
        haptics_.Stop();
        glyph_.Stop();
        port_.Stop();                           // what is set in the driver stays
        SaveSettings();
        SaveHistory();
    }

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    UINT taskbarCreated_ = 0, drawFailures_ = 0;
    UINT32 pointer_ = 0, pendingWidth_ = 0, pendingHeight_ = 0;
    LRESULT drawn_ = 0, resizes_ = 0;
    bool software_ = false, pressed_ = false, finished_ = false, visible_ = false, ticking_ = false, diagnosing_ = false, resizePending_ = false;
    bool inTray_ = false, trayVersion4_ = false, menuOpen_ = false, displayOff_ = false;
    HPOWERNOTIFY powerNotify_ = nullptr;
    int firstShow_ = 0;                         // how to show the window for the first time, 0: done
    std::atomic<bool> posted_{false};
    std::wstring folder_, tip_;
    ui::Autostart autostart_;
    ComPtr<ID2D1Factory> d2d_;
    ComPtr<IDWriteFactory> write_;
    ComPtr<ID2D1HwndRenderTarget> target_;
    Settings settings_;                         // Port: what the switches show
    port::Wish saved_;                          // what the user chose last
    Model model_;
    Gui gui_;
    View view_;
    port::Notifier notifier_;
    motor::RawInputSource input_;
    uint32_t portSeen_ = 0, portSent_ = 0, flashSent_ = 0, rateSent_ = 0, diagnoseSent_ = 0, simSwitchSent_ = 0, ufsQuerySent_ = 0;
    double historySaved_ = Now();
    // The threads, in an order in which nobody outlives what it uses.
    HapticsWorker haptics_;
    AudioHub audio_{[this](const motor::Hit& hit) { haptics_.Play(hit); }};
    GlyphWorker glyph_{audio_};
    boost::Guard boost_;                        // Battery Share and the light never at once
    PortWorker port_{boost_};
    FlashWorker flash_{boost_};
    TouchWakeWorker touch_;
    ProximityBridge proximity_{[this](bool nearObj) { touch_.SetProximity(nearObj); }};
    SystemWorker system_;
};

} // namespace

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    bool tray = false, software = false, resetSensorGuard = false;
    int tab = 0;
    std::wstring data, autostart, queryUfsPath;
    for (int i = 1; i < __argc; ++i) {
        const std::wstring option = __wargv[i];
        if (option == L"--tray" || option == L"--minimized") tray = true;
        if (option == L"--software") software = true;
        if (option == L"--tab" && i + 1 < __argc) tab = _wtoi(__wargv[++i]);
        if (option == L"--data" && i + 1 < __argc) data = __wargv[++i];
        if (option == L"--autostart") autostart = i + 1 < __argc ? __wargv[++i] : L"?";
        if (option == L"--reset-sensor-guard") resetSensorGuard = true;
        if (option == L"--query-ufs" && i + 1 < __argc) queryUfsPath = __wargv[++i];
    }
    if (!queryUfsPath.empty()) return sys::WriteUfsSnapshotFile(queryUfsPath) ? 0 : 1;
    if (resetSensorGuard) return static_cast<int>(sys::EncodeGuardExitCode(sys::ResetAndStartSensorRpc()));
    if (!data.empty()) CreateDirectoryW(data.c_str(), nullptr);
    if (!autostart.empty()) {
        if (autostart != L"on" && autostart != L"off") return 2;
        return MakeAutostart(data).Set(autostart == L"on") == ERROR_SUCCESS ? 0 : 1;
    }
    // One program at a time: two would work against each other.
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kMutex);
    for (int tries = 0; GetLastError() == ERROR_ALREADY_EXISTS; ++tries) {
        // FindWindow() also finds a hidden window.
        if (const HWND other = FindWindowW(kClassName, nullptr)) {
            if (tray) return 0;                 // already running, and nobody asked for the window
            DWORD process = 0;
            GetWindowThreadProcessId(other, &process);
            AllowSetForegroundWindow(process);
            // Only an answer counts: a program that is just ending does not give one.
            DWORD_PTR shown = 0;
            if (SendMessageTimeoutW(other, WM_SHOW_AGAIN, 0, 0, SMTO_ABORTIFHUNG, 3000, &shown) && shown == 1) return 0;
        }
        // It has no window yet, or it is about to end: then this one takes over.
        if (tries == 50) return 1;
        if (mutex) CloseHandle(mutex);
        Sleep(100);
        mutex = CreateMutexW(nullptr, FALSE, kMutex);
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1;
    int result = 0;
    {
        const std::unique_ptr<App> app = std::make_unique<App>();
        result = app->Run(instance, tray, software, tab, data);
    }
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return result;
}
