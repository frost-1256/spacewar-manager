// SPDX-License-Identifier: MIT
//
// \\.\EpiHaptics as an IDevice.
#pragma once
#include "../common/device_link.hxx"
#include "../ioctl/layout.hxx"
#include "player.hxx"

namespace epi {
namespace motor {

class HapticsDevice final : public IDevice {
public:
    ui::DeviceLink Link{EPIHAPTICS_USER_PATH};

    bool Open() override { return Link.Open(); }
    void Close() override { Link.Close(); }
    DevResult Status(DevStatus* out) override
    {
        EPIHAP_STATUS s = {};
        const DevResult result = Of(Link.Read(IOCTL_EPIHAP_STATUS, &s));
        if (result != DevResult::Ok) return result;
        out->Playing = (s.Flags & EPIHAP_FLAG_PLAYING) != 0;
        out->Blocked = s.Blocked;
        out->Plays = s.Plays;
        out->Fault = s.LastFault;
        out->LastError = s.LastError;
        out->BusErrors = s.BusErrors;
        out->WatchdogStops = s.WatchdogStops;
        return result;
    }
    DevResult Send(const Hit& hit) override
    {
        const ULONG strength = static_cast<ULONG>(hit.Strength);
        if (hit.What == Hit::Kind::Stop) return Of(Link.Call(IOCTL_EPIHAP_STOP));
        if (hit.What == Hit::Kind::Buzz) return Of(Link.Write(IOCTL_EPIHAP_PLAY_DIRECT, EPIHAP_DIRECT{hit.Ms, strength}));
        return Of(Link.Write(IOCTL_EPIHAP_PLAY_EFFECT, EPIHAP_EFFECT{hit.Effect, strength, 0}));
    }

    static DevResult Of(DWORD error)
    {
        switch (error) {
        case ERROR_SUCCESS: return DevResult::Ok;
        case ERROR_BUSY: return DevResult::Busy;
        case ERROR_ACCESS_DENIED: return DevResult::Denied;
        case ERROR_BAD_LENGTH:
        case ERROR_IO_DEVICE:
        case ERROR_NOT_READY:
        case ERROR_INVALID_PARAMETER: return DevResult::Failed;
        default: return DevResult::Gone;
        }
    }
};

} // namespace motor
} // namespace epi
