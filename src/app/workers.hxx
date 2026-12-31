// SPDX-License-Identifier: MIT
//
// The threads behind the window, one for each driver and one for slow questions to Windows. None of
// them polls without a reason: with a hidden window and nothing switched on they all sleep. News are
// announced through one callback; the window then takes a copy.
#pragma once
#include "../flash/flash.hxx"
#include "../glyph/glyph_device.hxx"
#include "../haptics/haptics_device.hxx"
#include "../port/history.hxx"
#include "../port/port_device.hxx"
#include "audio_hub.hxx"
#include "ui.hxx"
#include <condition_variable>
#include <thread>

namespace epi {
namespace app {

inline double Now()
{
    LARGE_INTEGER frequency, counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / static_cast<double>(frequency.QuadPart);
}
inline int64_t WallTime()
{
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return static_cast<int64_t>(((static_cast<uint64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime) - 116444736000000000ull) / 10000000);
}

enum class Watch { Hidden, Visible, Page };     // the window; Page: the page of this driver is open
constexpr double kForever = -1;

// --- How long each thread may sleep. Seconds, kForever: until somebody wakes it. ---
inline double PortWait(const port::Snapshot& n, bool waiting, Watch watch)
{
    if (waiting) return 0.1;
    if (!n.Connected) return watch == Watch::Hidden ? 60 : 3;                   // a new device also wakes it
    if (watch != Watch::Hidden || n.Now.Reverse) return 1;                      // battery share: the driver may end it at any time
    return 30;                                                                  // the history
}
inline bool GlyphAnimated(const led::Settings& s, const led::Snapshot& n)
{
    if (!s.On) return false;
    switch (s.ActiveMode) {
    case led::Mode::Effect: case led::Mode::Music: return true;
    case led::Mode::Sequence: return n.Playing;
    case led::Mode::Battery: return n.Power.Charging ? s.Battery.PulseDot || s.Battery.PulseRing : s.Battery.LowRed && n.Power.Percent >= 0 && n.Power.Percent <= 15;
    default: return false;
    }
}
inline constexpr double kGlyphMinRest = 0.010;  // always yield >= 10 ms between bit-banged I2C ticks
inline double GlyphWait(const led::Settings& s, const led::Snapshot& n, bool settled, Watch watch)
{
    const bool passive = !s.On || s.ActiveMode == led::Mode::Passthrough;
    if (!n.Connected) {
        if (watch == Watch::Page && GlyphAnimated(s, n)) return 1.0 / 30;       // the preview
        return watch != Watch::Hidden ? 1 : passive ? kForever : 60;
    }
    if (GlyphAnimated(s, n)) return s.ActiveMode == led::Mode::Music ? 1.0 / 40 : 1.0 / 30;
    if (!settled) return 0.25;
    if (watch == Watch::Page) return s.On && s.ActiveMode == led::Mode::Passthrough ? 1.0 / 30 : 0.25;
    if (watch == Watch::Visible) return 1;
    return s.On && s.ActiveMode == led::Mode::Battery ? 30 : kForever;
}
inline double GlyphRest(double wait, double next, double now, double* nextOut)
{
    double target = next + wait;
    double left = target - now;
    if (left < kGlyphMinRest) {
        left = kGlyphMinRest;
        target = now + left;
    }
    if (nextOut) *nextOut = target;
    return left;
}
inline double HapticsWait(const motor::Settings& s, const motor::Snapshot& n, Watch watch)
{
    if (watch == Watch::Page) return 0.25;
    if (watch == Watch::Visible) return 1;
    const bool wanted = s.Enabled && (s.Touch.On || s.Touch.Mouse || s.Keys.On || s.Music.On);
    return n.Connected || !wanted ? kForever : 60;
}
inline double FlashWait(const flash::Snapshot& n, Watch watch, double now)
{
    if (n.Connected && n.RestUntil > now) return n.RestUntil - now + 0.02;
    if (n.Lit()) return watch == Watch::Hidden ? 5 : 1;
    if (watch == Watch::Hidden) return kForever;
    return n.Connected ? 2 : 3;
}

class Worker {
public:
    virtual ~Worker() { Join(); }
    void Start(std::function<void()> news)
    {
        news_ = std::move(news);
        thread_ = std::thread([this] { Run(); });
    }
    void Stop() { Join(); }
    void SetWatch(Watch watch)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (watch_ == watch) return;
        watch_ = watch;
        Poke();
    }
    // Devices have come or gone: look for the driver at once.
    void Retry()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        retry_ = true;
        Poke();
    }

protected:
    virtual void Run() = 0;
    void Poke() { poked_ = true; wake_.notify_one(); }      // with the lock
    void Rest(std::unique_lock<std::mutex>& lock, double seconds)
    {
        const auto ready = [this] { return quit_ || poked_; };
        if (seconds < 0) wake_.wait(lock, ready);
        else (void)wake_.wait_for(lock, std::chrono::duration<double>(seconds), ready);
        poked_ = false;
    }
    void Join()
    {
        { const std::lock_guard<std::mutex> lock(mutex_); quit_ = true; }
        wake_.notify_one();
        if (thread_.joinable()) thread_.join();
    }
    bool TakeRetry() { const bool r = retry_; retry_ = false; return r; }

    std::function<void()> news_;
    std::thread thread_;
    std::mutex mutex_;                          // everything below, and the state of the derived classes
    std::condition_variable wake_;
    Watch watch_ = Watch::Hidden;
    bool quit_ = false, poked_ = false, retry_ = false;
};

// ---------------------------------------------------------------------------------------
class PortWorker final : public Worker {
public:
    port::PortDevice Device;
    explicit PortWorker(boost::Guard& guard) : Device(guard) {}
    ~PortWorker() override { Join(); }

    void Prepare(const port::Wish& saved, bool apply, const std::string& history)
    {
        controller_ = std::make_unique<port::Controller>(Device, saved, apply);
        (void)history_.Load(history, WallTime());
    }
    uint32_t Want(const port::Wish& wish)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        wish_ = wish;
        wished_ = true;
        Poke();
        return ++number_;
    }
    bool Read(port::Snapshot* snapshot, port::History* history, uint32_t* seen)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (*seen == changes_) return false;
        *seen = changes_;
        *snapshot = snapshot_;
        *history = history_;
        return true;
    }
    std::string SaveHistory()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return history_.Save();
    }

private:
    void Run() override
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!quit_) {
            if (wished_) { controller_->Want(wish_, number_, Now()); wished_ = false; }
            if (TakeRetry()) controller_->Retry();
            lock.unlock();
            controller_->Step(Now());
            const port::Snapshot now = controller_->State();
            lock.lock();
            const bool fresh = now.Connected && now.Polls != snapshot_.Polls;
            if (fresh && port::StateOf(now.Status) != port::PowerState::NoData) history_.Add(port::SampleOf(now.Status, now.Thermal, WallTime()));
            const bool news = fresh || now.Connected != snapshot_.Connected || now.OldDriver != snapshot_.OldDriver;
            snapshot_ = now;
            if (news) {
                ++changes_;
                lock.unlock();
                news_();
                lock.lock();
            }
            if (!quit_ && !wished_) Rest(lock, PortWait(now, controller_->Waiting(), watch_));
        }
        lock.unlock();
        Device.Close();
    }

    std::unique_ptr<port::Controller> controller_;          // only the thread, after Start()
    port::Wish wish_;
    port::Snapshot snapshot_;
    port::History history_;
    uint32_t number_ = 0, changes_ = 1;
    bool wished_ = false;
};

// ---------------------------------------------------------------------------------------
class GlyphWorker final : public Worker {
public:
    led::GlyphDevice Device;
    explicit GlyphWorker(AudioHub& audio) : audio_(audio) {}
    ~GlyphWorker() override { Join(); }

    void Prepare(const led::Settings& settings, bool adopt) { settings_ = settings; adopt_ = adopt; }
    // Hands over the settings of the window. If the thread took currents over from the driver in the
    // meantime, *settings gets them first.
    void Send(led::Settings* settings)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        Merge(settings);
        settings_ = *settings;
        adopt_ = false;
        Poke();
    }
    void Transport(bool playing, uint32_t step)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        transport_ = true;
        playing_ = playing;
        step_ = step;
        snapshot_.Playing = playing;            // the window asks again before the thread runs
        snapshot_.Step = step;
        Poke();
    }
    // The diagnostics page wants to see more.
    void SetDiagnose(bool on)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (diagnose_ == on) return;
        diagnose_ = on;
        Poke();
    }
    led::Snapshot Read(led::Settings* settings)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        Merge(settings);
        return snapshot_;
    }

private:
    void Merge(led::Settings* settings)
    {
        if (!adopted_) return;
        settings->Current = settings_.Current;
        settings->Raw.Scaling = settings_.Raw.Scaling;
        adopted_ = false;
    }
    void Run() override
    {
        // Keep normal priority: EpiGlyph bit-bangs I2C with KeStallExecutionProcessor, so
        // AboveNormal can starve DWM/GPU/camera threads during continuous patterns.
        HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        led::Controller controller(Device);
        double last = Now(), next = last, powerAt = -1e9, diagnoseAt = -1e9;
        std::optional<led::DevDiagnostics> known;
        led::PowerInfo power;
        led::Settings local;
        std::unique_lock<std::mutex> lock(mutex_);
        while (!quit_) {
            local = settings_;
            const bool adopt = adopt_;
            if (transport_) { controller.Sequencer().Seek(step_); controller.Sequencer().Playing = playing_; transport_ = false; }
            if (TakeRetry()) controller.Retry();
            const Watch watch = watch_;
            const bool diagnose = diagnose_;
            lock.unlock();

            const double now = Now();
            const float dt = static_cast<float>(std::clamp(now - last, 0.0, 3600.0));
            last = now;
            if (now >= powerAt) { power = ReadPower(); powerAt = now + 1; }
            const bool music = local.On && local.ActiveMode == led::Mode::Music;
            const led::AudioFeatures audio = music ? audio_.Lights.Analyze(local.Music, std::clamp(dt, 0.001f, 0.25f)) : led::AudioFeatures{};
            led::Snapshot snapshot;
            const bool changed = controller.Tick(&local, adopt, dt, power, audio, &snapshot);
            led::DevDiagnostics diagnostics;
            if (diagnose && now >= diagnoseAt) {
                diagnoseAt = now + 1;
                known.reset();
                if (snapshot.Connected && Device.Diagnostics(&diagnostics) == led::DevResult::Ok) known = diagnostics;
            }
            if (diagnose && snapshot.Connected) snapshot.Diagnostics = known;

            lock.lock();
            if (changed && adopt_) {
                settings_.Current = local.Current;
                settings_.Raw.Scaling = local.Raw.Scaling;
                adopted_ = true;
            }
            if (changed) adopt_ = false;
            const double wait = GlyphWait(local, snapshot, controller.Settled(), watch);
            const bool news = snapshot.Connected != snapshot_.Connected || changed || (watch != Watch::Hidden && wait > 0.05);      // a moving picture is drawn by a timer
            if (!transport_) snapshot_ = snapshot;
            if (news) {
                lock.unlock();
                news_();
                lock.lock();
            }
            if (quit_) break;
            if (wait < 0 || wait > 0.05) { Rest(lock, wait); next = Now(); continue; }
            // High-resolution timer with a mandatory cooldown so bit-banged I2C overruns never spin.
            poked_ = false;
            lock.unlock();
            const double left = GlyphRest(wait, next, Now(), &next);
            LARGE_INTEGER due;
            due.QuadPart = -std::max<LONGLONG>(1, static_cast<LONGLONG>(left * 1e7));
            if (!timer || !SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) || WaitForSingleObject(timer, 1000) != WAIT_OBJECT_0) Sleep(15);
            lock.lock();
        }
        local = settings_;
        lock.unlock();
        controller.Finish(local.ReleaseOnExit);
        if (timer) CloseHandle(timer);
    }
    static led::PowerInfo ReadPower()
    {
        SYSTEM_POWER_STATUS s = {};
        led::PowerInfo p;
        if (!GetSystemPowerStatus(&s) || s.BatteryLifePercent > 100) return p;
        p.Percent = s.BatteryLifePercent;
        p.Charging = s.ACLineStatus == 1;
        return p;
    }

    AudioHub& audio_;
    led::Settings settings_;
    led::Snapshot snapshot_;
    bool adopt_ = false, adopted_ = false, transport_ = false, playing_ = false, diagnose_ = false;
    uint32_t step_ = 0;
};

// ---------------------------------------------------------------------------------------
class HapticsWorker final : public Worker {
public:
    motor::HapticsDevice Device;
    ~HapticsWorker() override { Join(); }

    void Send(const motor::Settings& settings)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        settings_ = settings;
        Poke();
    }
    void Play(motor::Hit hit)
    {
        hit.At = Now();
        const std::lock_guard<std::mutex> lock(mutex_);
        mail_.Put(hit);
        Poke();
    }
    motor::Snapshot Read()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return snapshot_;
    }

private:
    void Run() override
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        motor::Player player(Device);
        std::unique_lock<std::mutex> lock(mutex_);
        while (!quit_) {
            motor::Hit hit;
            const bool full = mail_.Take(&hit), looked = watch_ != Watch::Hidden;
            if (TakeRetry()) player.Retry();
            lock.unlock();
            if (full) player.Play(hit, Now());
            else player.Idle(looked, Now());
            const motor::Snapshot now = player.State(Now());
            lock.lock();
            const bool news = now.Connected != snapshot_.Connected ||
                              (looked && (now.Hits != snapshot_.Hits || now.Heat != snapshot_.Heat || now.LastResult != snapshot_.LastResult || now.Status.Plays != snapshot_.Status.Plays || now.Status.Blocked != snapshot_.Status.Blocked || now.Status.BusErrors != snapshot_.Status.BusErrors));
            snapshot_ = now;
            if (news) {
                lock.unlock();
                news_();
                lock.lock();
            }
            if (!quit_ && !mail_.Full()) Rest(lock, HapticsWait(settings_, now, watch_));
        }
        lock.unlock();
        Device.Close();
    }

    motor::Settings settings_;
    motor::Mailbox mail_;
    motor::Snapshot snapshot_;
};

// ---------------------------------------------------------------------------------------
class FlashWorker final : public Worker {
public:
    flash::FlashDevice Device;
    explicit FlashWorker(boost::Guard& guard) : Device(guard) {}
    ~FlashWorker() override { Join(); }

    // The newest wish counts: a slider that moves does not fill a queue.
    uint32_t Want(const flash::Wish& wish)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        wish_ = wish;
        wished_ = true;
        Poke();
        return ++number_;
    }
    flash::Snapshot Read()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return snapshot_;
    }

private:
    void Run() override
    {
        flash::Controller controller(Device);
        std::unique_lock<std::mutex> lock(mutex_);
        while (!quit_) {
            const flash::Wish wish = wish_;
            const bool wished = wished_;
            const uint32_t number = number_;
            wished_ = false;
            if (TakeRetry() || wished) controller.Retry();
            lock.unlock();
            controller.Step(wished ? &wish : nullptr, number, Now());
            const flash::Snapshot now = controller.State();
            lock.lock();
            const bool news = wished || now.Connected != snapshot_.Connected || now.RestUntil != snapshot_.RestUntil || memcmp(&now.Status, &snapshot_.Status, offsetof(EPIFLASH_STATUS, BusReads)) != 0;
            snapshot_ = now;
            if (news) {
                lock.unlock();
                news_();
                lock.lock();
            }
            if (!quit_ && !wished_) Rest(lock, FlashWait(now, watch_, Now()));
        }
        lock.unlock();
        controller.Finish();
    }

    flash::Wish wish_;
    flash::Snapshot snapshot_;
    uint32_t number_ = 0;
    bool wished_ = false;
};

// ---------------------------------------------------------------------------------------
class TouchWakeWorker final : public Worker {
public:
    TouchDevice Device;
    ~TouchWakeWorker() override { Join(); }

    void Prepare(bool dt2w, bool pocketGuard)
    {
        dt2w_ = dt2w;
        pocketGuard_ = pocketGuard;
        configDirty_ = true;
    }
    void SendConfig(bool dt2w, bool pocketGuard)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        dt2w_ = dt2w;
        pocketGuard_ = pocketGuard;
        configDirty_ = true;
        Poke();
    }
    void SetProximity(bool nearObj)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        pocketNear_ = nearObj;
        proxDirty_ = true;
        Poke();
    }
    TouchSnapshot Read()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return snapshot_;
    }

private:
    void Run() override
    {
        TouchController controller(Device);
        std::unique_lock<std::mutex> lock(mutex_);
        while (!quit_) {
            const bool retry = TakeRetry();
            const bool cfgDirty = configDirty_;
            const bool dt2w = dt2w_, guard = pocketGuard_;
            const bool proxDirty = proxDirty_;
            const bool nearObj = pocketNear_;
            const Watch watch = watch_;
            configDirty_ = false;
            proxDirty_ = false;
            lock.unlock();

            if (retry) controller.Retry();
            if (cfgDirty) controller.SyncConfig(dt2w, guard);
            if (proxDirty) controller.SetProximity(nearObj);
            controller.Step(watch == Watch::Page);
            const TouchSnapshot now = controller.State();

            lock.lock();
            const bool news = now.Connected != snapshot_.Connected ||
                              now.OldDriver != snapshot_.OldDriver ||
                              now.Status.WakeCount != snapshot_.Status.WakeCount ||
                              now.Status.PocketBlockedCount != snapshot_.Status.PocketBlockedCount ||
                              now.Status.Flags != snapshot_.Status.Flags;
            snapshot_ = now;
            if (news) {
                lock.unlock();
                news_();
                lock.lock();
            }
            if (!quit_ && !configDirty_ && !proxDirty_ && !retry_) {
                const double wait = watch == Watch::Page ? (now.Connected ? 2.0 : 5.0) : kForever;
                Rest(lock, wait);
            }
        }
        lock.unlock();
        controller.Close();
    }

    TouchSnapshot snapshot_;
    bool dt2w_ = false, pocketGuard_ = true, pocketNear_ = false;
    bool configDirty_ = true, proxDirty_ = false;
};

// ---------------------------------------------------------------------------------------
// Devices, display and rotation. Only on request.
class SystemWorker final : public Worker {
public:
    struct Result {
        sys::DeviceScan Devices;
        sys::DisplayInfo Display;
        sys::Rotation Rotation = sys::Rotation::Unknown;
        uint32_t Legacy = 0, Studios = 0;
        LONG RateError = DISP_CHANGE_SUCCESSFUL;
        uint32_t RateNumber = 0;                // of the last SetRate()
        bool RotationFailed = false, Known = false;
        sys::GuardOutcome Guard;
        sys::PlatformInfo Platform;             // only after Diagnose()
        uint32_t DiagnoseNumber = 0;            // of the last one
        sys::CellularInfo Cellular;
        sys::SimSwitchOutcome SimSwitch;
        uint32_t SimSwitchNumber = 0;
        sys::UfsInfo Ufs;
        sys::UfsQueryOutcome UfsQuery;
        uint32_t UfsQueryNumber = 0;
    };
    ~SystemWorker() override { Join(); }
    void Prepare(HWND window, const ui::Autostart& autostart) { window_ = window; autostart_ = autostart; }

    void Scan() { const std::lock_guard<std::mutex> lock(mutex_); scan_ = true; Poke(); }
    uint32_t SetRate(int hz) { const std::lock_guard<std::mutex> lock(mutex_); hz_ = hz; Poke(); return ++rateNumber_; }
    // Everything of Scan(), and how Windows is set up. clearGuard: AutoGuard of EpiSensorRpc before that.
    uint32_t Diagnose(bool clearGuard) { const std::lock_guard<std::mutex> lock(mutex_); clear_ = clear_ || clearGuard; scan_ = diagnose_ = true; Poke(); return ++diagnoseNumber_; }
    void SetRotation(bool on) { const std::lock_guard<std::mutex> lock(mutex_); rotation_ = on; Poke(); }
    uint32_t SwitchSim(int slot) { const std::lock_guard<std::mutex> lock(mutex_); simSlot_ = slot; simSwitch_ = true; Poke(); return ++simSwitchNumber_; }
    void RefreshUfs() { const std::lock_guard<std::mutex> lock(mutex_); ufsRefresh_ = true; Poke(); }
    uint32_t QueryUfsElevated() { const std::lock_guard<std::mutex> lock(mutex_); ufsElevated_ = true; Poke(); return ++ufsQueryNumber_; }
    Result Read()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return result_;
    }

private:
    void Run() override
    {
        std::unique_lock<std::mutex> lock(mutex_);
        Result now;
        double cellularRefreshAt = 0;
        while (!quit_) {
            const bool scan = scan_, diagnose = diagnose_, clear = clear_;
            const bool simSwitch = simSwitch_, ufsRefresh = ufsRefresh_, ufsElevated = ufsElevated_;
            const int hz = hz_, simSlot = simSlot_;
            const uint32_t number = rateNumber_, diagnoseNumber = diagnoseNumber_;
            const uint32_t simNumber = simSwitchNumber_, ufsNumber = ufsQueryNumber_;
            const std::optional<bool> rotation = rotation_;
            scan_ = diagnose_ = clear_ = simSwitch_ = ufsRefresh_ = ufsElevated_ = false;
            hz_ = 0;
            rotation_.reset();
            bool delayedCellular = false;
            if (!scan && hz == 0 && !rotation && !simSwitch && !ufsRefresh && !ufsElevated) {
                if (cellularRefreshAt > 0) {
                    const double left = cellularRefreshAt - Now();
                    if (left <= 0) { cellularRefreshAt = 0; delayedCellular = true; }
                    else { Rest(lock, left); continue; }
                } else {
                    Rest(lock, kForever);
                    continue;
                }
            }
            lock.unlock();
            if (hz != 0) { now.RateError = sys::SetRate(sys::ReadDisplay(window_), hz); now.RateNumber = number; }
            if (rotation) now.RotationFailed = sys::WriteRotation(*rotation) != ERROR_SUCCESS;
            if (diagnose) now.Guard = clear ? (sys::Elevated() ? sys::ResetAndStartSensorRpc() : sys::ResetAndStartSensorRpcElevated(window_)) : sys::GuardOutcome{};
            if (simSwitch) {
                now.SimSwitch = sys::SwitchSimSlot(simSlot);
                now.SimSwitchNumber = simNumber;
                now.Cellular = sys::QueryCellular();
                cellularRefreshAt = Now() + 1.5;
            } else if (delayedCellular) {
                now.Cellular = sys::QueryCellular();
            }
            if (ufsElevated) {
                sys::ReadUfsRegistry(&now.Ufs);
                if (sys::Elevated()) {
                    now.Ufs = sys::ReadUfs(true);
                    now.UfsQuery = {sys::UfsQueryResult::Ok, ERROR_SUCCESS};
                } else {
                    now.UfsQuery = sys::QueryUfsElevated(window_, &now.Ufs);
                }
                now.UfsQueryNumber = ufsNumber;
            } else if (ufsRefresh) {
                now.Ufs = sys::ReadUfs(true);
                now.UfsQuery = {};
            }
            if (!delayedCellular || scan || diagnose || hz != 0 || rotation || simSwitch || ufsRefresh || ufsElevated) {
                now.Display = sys::ReadDisplay(window_);
                now.Rotation = sys::ReadRotation();
            }
            if (scan) {
                now.Devices = sys::ScanDevices();
                now.Legacy = autostart_.Legacy();
                now.Studios = 0;
                for (int i = 0; i < ui::kLegacyCount; ++i) if (FindWindowW((std::wstring(ui::kLegacyValues[i]) + L"Window").c_str(), nullptr)) now.Studios |= 1u << i;
                if (!simSwitch && !delayedCellular) now.Cellular = sys::QueryCellular();
                if (!ufsRefresh && !ufsElevated) now.Ufs = sys::ReadUfs(true);
                now.Known = true;
            }
            if (diagnose) {
                now.Platform = sys::ReadPlatform(WallTime());
                if (!scan && !ufsRefresh && !ufsElevated) now.Ufs = sys::ReadUfs(true);
                now.DiagnoseNumber = diagnoseNumber;
            }
            lock.lock();
            result_ = now;
            lock.unlock();
            news_();
            lock.lock();
        }
    }

    HWND window_ = nullptr;
    ui::Autostart autostart_;
    Result result_;
    bool scan_ = false, diagnose_ = false, clear_ = false;
    bool simSwitch_ = false, ufsRefresh_ = false, ufsElevated_ = false;
    int hz_ = 0, simSlot_ = -1;
    uint32_t rateNumber_ = 0, diagnoseNumber_ = 0, simSwitchNumber_ = 0, ufsQueryNumber_ = 0;
    std::optional<bool> rotation_;
};

} // namespace app
} // namespace epi
