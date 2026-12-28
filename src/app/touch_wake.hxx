// SPDX-License-Identifier: MIT
//
// Interface to \\.\FT3680Ctrl (FT3680Touch 24.0.0.5+): Double-Tap-to-Wake config,
// proximity pocket-guard state, and status counters.
#pragma once
#include "../common/device_link.hxx"
#include "../ioctl/ft3680_ioctl.h"
#include <optional>

namespace epi {
namespace app {

// Pure predicate: only keep the Windows proximity sensor subscribed while the
// display is OFF and both DT2W and Pocket Guard are enabled (zero idle power).
inline bool NeedProximitySubscription(bool displayOff, bool dt2w, bool pocketGuard)
{
    return displayOff && dt2w && pocketGuard;
}

struct TouchSnapshot {
    bool Connected = false;
    bool OldDriver = false;
    FT3680_STATUS Status = {};
};

class ITouchDevice {
public:
    virtual ~ITouchDevice() = default;
    virtual bool Open() = 0;
    virtual void Close() = 0;
    virtual DWORD ReadStatus(FT3680_STATUS* status) = 0;
    virtual DWORD SetConfig(bool dt2w, bool pocketGuard) = 0;
    virtual DWORD SetProximity(bool nearObj) = 0;
};

class TouchDevice final : public ITouchDevice {
public:
    ui::DeviceLink Link{FT3680_USER_PATH};

    bool Open() override { return Link.Open(); }
    void Close() override { Link.Close(); }
    DWORD ReadStatus(FT3680_STATUS* status) override { return Link.Read(IOCTL_FT3680_STATUS, status); }
    DWORD SetConfig(bool dt2w, bool pocketGuard) override
    {
        const FT3680_CONFIG cfg = {dt2w ? 1u : 0u, pocketGuard ? 1u : 0u};
        return Link.Write(IOCTL_FT3680_SET_CONFIG, cfg);
    }
    DWORD SetProximity(bool nearObj) override
    {
        const FT3680_PROXIMITY prox = {nearObj ? 1u : 0u};
        return Link.Write(IOCTL_FT3680_SET_PROXIMITY, prox);
    }
};

class TouchController {
public:
    explicit TouchController(ITouchDevice& device) : device_(device) {}

    void Retry() { retry_ = true; }
    void SyncConfig(bool dt2w, bool pocketGuard)
    {
        dt2w_ = dt2w;
        pocketGuard_ = pocketGuard;
        configDirty_ = true;
    }
    void SetProximity(bool nearObj)
    {
        pocketNear_ = nearObj;
        proxDirty_ = true;
    }

    TouchSnapshot State() const { return state_; }

    void Step(bool wantStatus)
    {
        if (!state_.Connected) {
            if (!retry_ && !configDirty_ && !proxDirty_ && !wantStatus) return;
            retry_ = false;
            if (!device_.Open()) {
                state_ = {};
                return;
            }
            FT3680_STATUS st = {};
            const DWORD err = device_.ReadStatus(&st);
            if (err == ERROR_BAD_LENGTH || err == ERROR_INVALID_FUNCTION ||
                (err == ERROR_SUCCESS && st.Version != FT3680_IOCTL_VERSION)) {
                device_.Close();
                state_ = {};
                state_.OldDriver = true;
                return;
            }
            if (err != ERROR_SUCCESS) {
                device_.Close();
                state_ = {};
                return;
            }
            state_.Connected = true;
            state_.OldDriver = false;
            state_.Status = st;
            configDirty_ = true;
        }

        if (configDirty_) {
            const DWORD err = device_.SetConfig(dt2w_, pocketGuard_);
            if (err == ERROR_SUCCESS) configDirty_ = false;
            else if (err != ERROR_INVALID_PARAMETER) { Drop(); return; }
        }
        if (proxDirty_) {
            const DWORD err = device_.SetProximity(pocketNear_);
            if (err == ERROR_SUCCESS) proxDirty_ = false;
            else if (err != ERROR_INVALID_PARAMETER) { Drop(); return; }
        }
        if (wantStatus) {
            FT3680_STATUS st = {};
            const DWORD err = device_.ReadStatus(&st);
            if (err == ERROR_SUCCESS && st.Version == FT3680_IOCTL_VERSION) {
                state_.Status = st;
            } else if (err == ERROR_BAD_LENGTH || err == ERROR_INVALID_FUNCTION) {
                Drop();
                state_.OldDriver = true;
            } else {
                Drop();
            }
        }
    }

    void Close()
    {
        device_.Close();
        state_ = {};
    }

private:
    void Drop()
    {
        device_.Close();
        state_ = {};
    }

    ITouchDevice& device_;
    TouchSnapshot state_;
    bool dt2w_ = false;
    bool pocketGuard_ = true;
    bool pocketNear_ = false;
    bool configDirty_ = true;
    bool proxDirty_ = false;
    bool retry_ = true;
};

} // namespace app
} // namespace epi
