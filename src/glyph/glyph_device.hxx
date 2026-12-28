// SPDX-License-Identifier: MIT
//
// \\.\EpiGlyph as an IDevice.
#pragma once
#include "../common/device_link.hxx"
#include "../ioctl/layout.hxx"
#include "controller.hxx"

namespace epi {
namespace led {

class GlyphDevice final : public IDevice {
public:
    ui::DeviceLink Link{EPIGLYPH_USER_PATH};

    bool Open() override { return Link.Open(); }
    void Close() override { Link.Close(); }
    DevResult Status(DevStatus* out) override
    {
        EPIGLYPH_STATUS s = {};
        const DevResult result = Of(Link.Read(IOCTL_EPIGLYPH_STATUS, &s));
        if (result != DevResult::Ok) return result;
        for (uint32_t i = 0; i < kChannels; ++i) out->Shown[i] = s.Levels[i];
        out->Current = static_cast<int>(s.GlobalCurrent);
        out->Direct = (s.Flags & EPIGLYPH_FLAG_DIRECT) != 0;
        out->Ready = (s.Flags & EPIGLYPH_FLAG_READY) != 0;
        out->HidHost = (s.Flags & EPIGLYPH_FLAG_AUTONOMOUS) == 0;
        out->LampArray = (s.Flags & EPIGLYPH_FLAG_LAMPARRAY) != 0;
        out->ChipId = s.ChipId;
        out->Transfers = s.Transfers;
        out->Failures = s.TransferFailures;
        out->HidReports = s.HidReports;
        return result;
    }
    DevResult Set(const Levels& levels) override
    {
        EPIGLYPH_SET set = {};
        set.Mask = glyph::kMaskChannels;
        for (uint32_t i = 0; i < kChannels; ++i) set.Levels[i] = levels[i];
        return Of(Link.Write(IOCTL_EPIGLYPH_SET, set));
    }
    DevResult Release() override { return Of(Link.Call(IOCTL_EPIGLYPH_RELEASE)); }
    DevResult SetCurrent(int current) override { return Of(Link.Write(IOCTL_EPIGLYPH_SET_GLOBAL_CURRENT, static_cast<ULONG>(current))); }
    DevResult SetScaling(const std::array<uint8_t, kChannels>& scaling) override
    {
        EPIGLYPH_SCALING set = {};
        set.Mask = glyph::kMaskChannels;
        for (uint32_t i = 0; i < kChannels; ++i) set.Scaling[i] = scaling[i];
        return Of(Link.Write(IOCTL_EPIGLYPH_SET_SCALING, set));
    }
    DevResult Currents(DevCurrents* out) override
    {
        EPIGLYPH_CURRENTS c = {};
        const DevResult result = Of(Link.Read(IOCTL_EPIGLYPH_GET_CURRENTS, &c));
        if (result != DevResult::Ok) return result;
        out->Current = static_cast<int>(c.GlobalCurrent);
        for (uint32_t i = 0; i < kChannels; ++i) { out->Wanted[i] = c.Wanted[i]; out->Active[i] = c.Active[i]; }
        return result;
    }

    DevResult Diagnostics(DevDiagnostics* out)
    {
        EPIGLYPH_DIAGNOSTICS d = {};
        const DevResult result = Of(Link.Read(IOCTL_EPIGLYPH_GET_DIAGNOSTICS, &d));
        if (result == DevResult::Ok) *out = {d.PinMismatches, d.ArbitrationLosses, d.Timeouts, d.LastFrameUs, d.MaxFrameUs, d.PinsLost != 0};
        return result;
    }

    static DevResult Of(DWORD error)
    {
        switch (error) {
        case ERROR_SUCCESS: return DevResult::Ok;
        case ERROR_BAD_LENGTH:
        case ERROR_INVALID_FUNCTION:
        case ERROR_NOT_SUPPORTED:
        case ERROR_INVALID_PARAMETER: return DevResult::Unsupported;
        case ERROR_DEVICE_HARDWARE_ERROR:
        case ERROR_IO_DEVICE: return DevResult::Hardware;
        default: return DevResult::Gone;
        }
    }
};

} // namespace led
} // namespace epi
