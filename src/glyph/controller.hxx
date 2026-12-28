// SPDX-License-Identifier: MIT
//
// What happens in one output frame: connection, currents, mode, picture. Without Windows
// calls, so that studio_test can drive it with a simulated driver.
#pragma once
#include "engine.hxx"
#include <optional>

namespace epi {
namespace led {

enum class DevResult { Ok, Unsupported, Hardware, Gone };

struct DevStatus {
    Levels Shown = {};
    int Current = 0;
    bool Direct = false, Ready = false, HidHost = false, LampArray = false;
    uint32_t ChipId = 0, Transfers = 0, Failures = 0, HidReports = 0;
};
struct DevCurrents {
    int Current = 0;
    std::array<uint8_t, kChannels> Wanted = {}, Active = {};
};

struct DevDiagnostics {                         // since driver 1.0.0.3
    uint32_t PinMismatches = 0, ArbitrationLosses = 0, Timeouts = 0, LastFrameUs = 0, MaxFrameUs = 0;
    bool PinsLost = false;
};

class IDevice {
public:
    virtual ~IDevice() = default;
    virtual bool Open() = 0;                    // true if it is or was already open
    virtual void Close() = 0;
    virtual DevResult Status(DevStatus* status) = 0;
    virtual DevResult Set(const Levels& levels) = 0;
    virtual DevResult Release() = 0;
    virtual DevResult SetCurrent(int current) = 0;
    virtual DevResult SetScaling(const std::array<uint8_t, kChannels>& scaling) = 0;
    virtual DevResult Currents(DevCurrents* currents) = 0;
};

struct Snapshot {
    bool Connected = false;
    bool LiveCurrents = false;                  // driver 1.0.0.2 or later
    DevResult LastResult = DevResult::Ok;
    DevStatus Status;
    DevCurrents Currents;
    Levels Shown = {};                          // the picture: from the driver, or the preview without one
    AudioFeatures Audio;
    PowerInfo Power;
    bool Playing = false;
    uint32_t Step = 0;
    std::optional<DevDiagnostics> Diagnostics;  // only while the diagnostics page is open
};

class Controller {
public:
    explicit Controller(IDevice& device) : device_(device) {}
    Engine& Sequencer() { return engine_; }
    // The driver shows what it should, and nothing has to be sent again.
    bool Settled() const { return connected_ && owned_ && backoff_ <= 0; }
    // Look for the driver with the next Tick().
    void Retry() { sinceOpen_ = kReopenSeconds; }

    // adopt: there are no saved settings, so take the currents that the driver uses.
    // Returns true if *settings was changed that way.
    bool Tick(Settings* settings, bool adopt, float dt, const PowerInfo& power, const AudioFeatures& audio, Snapshot* out)
    {
        bool changed = false;
        sincePoll_ += dt;
        sinceOpen_ += dt;
        backoff_ = std::max(0.0f, backoff_ - dt);
        if (!connected_ && sinceOpen_ >= kReopenSeconds) {
            sinceOpen_ = 0;
            if (device_.Open()) changed = Connected(settings, adopt);
        }
        if (Usable()) SendCurrents(*settings);

        const Levels picture = engine_.Render(*settings, dt, power, audio);
        const bool passthrough = settings->On && settings->ActiveMode == Mode::Passthrough;
        if (passthrough != passthrough_) owned_ = false;
        passthrough_ = passthrough;

        if (passthrough) {
            if (Usable() && !owned_) owned_ = Check(device_.Release());
        } else if (Usable() && (!owned_ || picture != sent_)) {
            owned_ = Check(device_.Set(picture));
            if (owned_) sent_ = picture;
        }
        if (connected_ && sincePoll_ >= (passthrough ? kPollLiveSeconds : kPollSeconds)) {
            sincePoll_ = 0;
            if (Check(device_.Status(&state_.Status)) && !passthrough && !state_.Status.Direct) owned_ = false;
            if (connected_ && state_.LiveCurrents) (void)Check(device_.Currents(&state_.Currents));
        }

        state_.Connected = connected_;
        state_.Shown = !passthrough ? picture : connected_ ? state_.Status.Shown : Levels{};
        state_.Audio = audio;
        state_.Power = power;
        state_.Playing = engine_.Playing;
        state_.Step = engine_.Step();
        *out = state_;
        return changed;
    }

    // At the end of the program. Dark, or back to Windows.
    void Finish(bool release)
    {
        if (!connected_) return;
        if (release) (void)device_.Release();
        else (void)device_.Set(Levels{});
        device_.Close();
        connected_ = false;
    }

private:
    static constexpr float kReopenSeconds = 2.0f, kPollSeconds = 0.25f, kPollLiveSeconds = 0.03f;

    bool Connected(Settings* s, bool adopt)
    {
        connected_ = true;
        owned_ = false;
        sentCurrent_ = 0;
        scalingKnown_ = false;
        const DevResult result = device_.Currents(&state_.Currents);
        state_.LiveCurrents = result == DevResult::Ok;
        if (result == DevResult::Gone) { Lost(); return false; }
        (void)Check(device_.Status(&state_.Status));
        if (!state_.LiveCurrents) return false;
        sentCurrent_ = state_.Currents.Current;
        sentScaling_ = state_.Currents.Wanted;
        scalingKnown_ = true;
        if (!adopt || adopted_ || sentCurrent_ == 0) return false;
        adopted_ = true;
        s->Current = sentCurrent_;
        s->Raw.Scaling = sentScaling_;
        return true;
    }
    void SendCurrents(const Settings& s)
    {
        if (!state_.LiveCurrents) return;
        bool sent = false;
        if (s.Current != sentCurrent_ && Check(device_.SetCurrent(s.Current))) { sentCurrent_ = s.Current; sent = true; }
        if (Usable() && (!scalingKnown_ || s.Raw.Scaling != sentScaling_) && Check(device_.SetScaling(s.Raw.Scaling))) {
            sentScaling_ = s.Raw.Scaling;
            scalingKnown_ = sent = true;
        }
        if (sent && connected_) (void)Check(device_.Currents(&state_.Currents));
    }
    // Every request to a chip that does not answer makes the driver start it again, so ask rarely.
    bool Usable() const { return connected_ && backoff_ <= 0; }
    bool Check(DevResult result)
    {
        if (result != DevResult::Ok || backoff_ <= 0) state_.LastResult = result;
        if (result == DevResult::Hardware) backoff_ = 1;
        if (result == DevResult::Gone) Lost();
        return result == DevResult::Ok;
    }
    void Lost()
    {
        device_.Close();
        connected_ = false;
        owned_ = false;
        sinceOpen_ = 0;
        state_.LastResult = DevResult::Gone;
    }

    IDevice& device_;
    Engine engine_;
    Snapshot state_;
    bool connected_ = false, owned_ = false, passthrough_ = false, adopted_ = false, scalingKnown_ = false;
    float backoff_ = 0, sincePoll_ = 1, sinceOpen_ = kReopenSeconds;
    Levels sent_ = {};
    int sentCurrent_ = 0;
    std::array<uint8_t, kChannels> sentScaling_ = {};
};

} // namespace led
} // namespace epi
