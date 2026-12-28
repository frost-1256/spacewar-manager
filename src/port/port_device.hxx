// SPDX-License-Identifier: MIT
//
// \\.\EpiPort as an IPort.
#pragma once
#include "../common/boost.hxx"
#include "controller.hxx"
#include <memory>

namespace epi {
namespace port {

class PortDevice final : public IPort {
public:
    ui::DeviceLink Link{EPIPORT_USER_PATH};
    explicit PortDevice(boost::Guard& guard) : guard_(guard) {}

    bool Open() override { return Link.Open(); }
    void Close() override { Link.Close(); }
    Dev Probe(EPIPORT_STATUS* status) override
    {
        const auto result = std::make_unique<EPIPORT_PROBE_RESULT>();
        const Dev dev = Of(Link.Read(IOCTL_EPIPORT_PROBE, result.get()));
        if (dev == Dev::Ok) *status = result->Status;
        return dev;
    }
    Dev Status(EPIPORT_STATUS* status) override { return Of(Link.Read(IOCTL_EPIPORT_STATUS, status)); }
    Dev Thermal(EPIPORT_THERMAL* thermal) override { return Of(Link.Read(IOCTL_EPIPORT_THERMAL, thermal)); }
    Dev StartUcsi() override { return Of(Link.Call(IOCTL_EPIPORT_START_UCSI)); }
    Dev SetCharge(const EPIPORT_CHARGE& charge) override { return Of(Link.Write(IOCTL_EPIPORT_SET_CHARGE, charge)); }
    Dev SetRole(const EPIPORT_ROLE& role) override { return Of(Link.Write(IOCTL_EPIPORT_SET_ROLE, role)); }
    Dev SetReverse(bool on) override
    {
        const auto send = [&] { return Of(Link.Write(IOCTL_EPIPORT_SET_REVERSE, static_cast<ULONG>(on ? 1 : 0))); };
        if (!on) return send();                 // off is always allowed
        Dev result = Dev::Unsure;
        switch (guard_.Share([&] { result = send(); })) {
        case boost::Block::None: return result;
        case boost::Block::Usb: return Dev::UsbOn;
        case boost::Block::Light: return Dev::LightOn;
        default: return Dev::Unsure;
        }
    }

    static Dev Of(DWORD error)
    {
        switch (error) {
        case ERROR_SUCCESS: return Dev::Ok;
        case ERROR_ACCESS_DENIED: return Dev::Denied;
        case ERROR_NOT_READY: return Dev::LowBattery;
        case ERROR_BUSY: return Dev::Warm;
        case ERROR_BAD_COMMAND: return Dev::Charging;
        case ERROR_IO_DEVICE:
        case ERROR_INVALID_PARAMETER:
        case ERROR_BAD_LENGTH:
        case ERROR_INSUFFICIENT_BUFFER:         // another version of the driver
        case ERROR_MORE_DATA: return Dev::Failed;
        default: return Dev::Gone;
        }
    }

private:
    boost::Guard& guard_;
};

} // namespace port
} // namespace epi
