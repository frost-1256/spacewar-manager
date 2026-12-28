// SPDX-License-Identifier: MIT
//
// What EpiPort is asked for, and its JSON form.
#pragma once
#include "../common/fields.hxx"
#include "../ioctl/layout.hxx"

namespace epi {
namespace port {

enum class Role { Default, Auto, Host, Device, Count };
inline constexpr const char* kRoleNames[] = {"default", "auto", "host", "device"};
static_assert(std::size(kRoleNames) == static_cast<size_t>(Role::Count) && EPIPORT_ROLE_AUTO == static_cast<ULONG>(Role::Auto) &&
              EPIPORT_ROLE_HOST == static_cast<ULONG>(Role::Host) && EPIPORT_ROLE_DEVICE == static_cast<ULONG>(Role::Device), "names");

// The driver refuses everything outside of this.
inline constexpr int kLimitMin = 50, kLimitMax = 100, kCurrentMinMa = 500, kCurrentMaxMa = 6500;

struct Wish {
    bool LimitOn = false, Bypass = false;
    int Limit = 80;                             // percent
    Role Usb = Role::Default;
    bool HostOnly = false;                      // for Auto
    bool Reverse = false;                       // reverse wireless charging
    bool CurrentOn = false;                     // limit of the battery current
    int CurrentMa = 3000;
    bool operator==(const Wish& o) const { return LimitOn == o.LimitOn && Bypass == o.Bypass && Limit == o.Limit && Usb == o.Usb && HostOnly == o.HostOnly && Reverse == o.Reverse &&
                                                       CurrentOn == o.CurrentOn && CurrentMa == o.CurrentMa; }
    bool operator!=(const Wish& o) const { return !(*this == o); }
};

// Bypass and Reverse are never saved.
template <class V, class S>
void Fields(V& v, S& w)
{
    v.Group("charge", [&](auto& g) {
        g.Flag("limitOn", w.LimitOn); g.Int("limit", w.Limit, kLimitMin, kLimitMax);
        g.Flag("currentOn", w.CurrentOn); g.Int("current", w.CurrentMa, kCurrentMinMa, kCurrentMaxMa);
    });
    v.Group("usb", [&](auto& g) { g.Name("role", w.Usb, kRoleNames); g.Flag("hostOnly", w.HostOnly); });
}

} // namespace port
} // namespace epi
