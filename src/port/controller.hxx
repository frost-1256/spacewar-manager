// SPDX-License-Identifier: MIT
//
// Between the interface and the driver: keeps the connection, sends what the user wants, and tells
// what is really set. Runs on the worker thread. No windows, no clock of its own.
#pragma once
#include "battery.hxx"
#include "settings.hxx"

namespace epi {
namespace port {

enum class Dev { Ok, Gone, Denied, LowBattery, Warm, Charging, Failed,
                 UsbOn, LightOn, Unsure };     // the last three: not even asked, see common/boost.hxx           // Charging: there is power from a charger
struct IPort {
    virtual ~IPort() = default;
    virtual bool Open() = 0;
    virtual void Close() = 0;
    virtual Dev Probe(EPIPORT_STATUS* status) = 0;      // only reads
    virtual Dev Status(EPIPORT_STATUS* status) = 0;
    virtual Dev Thermal(EPIPORT_THERMAL* thermal) = 0;  // only reads
    virtual Dev StartUcsi() = 0;
    virtual Dev SetCharge(const EPIPORT_CHARGE& charge) = 0;
    virtual Dev SetRole(const EPIPORT_ROLE& role) = 0;
    virtual Dev SetReverse(bool on) = 0;
};

enum class Trouble { None, Charge, Role, Reverse };
struct Snapshot {
    bool Connected = false, OldDriver = false, UcsiFailed = false;
    EPIPORT_STATUS Status = {};
    EPIPORT_THERMAL Thermal = {};               // Valid is 0 if it is not available
    Wish Now;                                   // what is set. Limit keeps its value while it is off
    uint32_t Handled = 0;                       // number of the last wish that was sent
    Trouble Last = Trouble::None;               // of the last wish
    Dev Why = Dev::Ok;
    uint32_t Polls = 0;
    Estimate Eta;
};

class Controller {
public:
    // saved: from the file. It is sent after the start if apply is set; bypass and reverse charging never are.
    Controller(IPort& port, const Wish& saved, bool apply) : port_(port), wish_(saved), pending_(apply)
    {
        wish_.Bypass = wish_.Reverse = false;
        out_.Now = wish_;
    }
    // The newest wish counts. While a slider moves, only the place where it stops is sent.
    void Want(const Wish& wish, uint32_t number, double now)
    {
        wish_ = wish;
        number_ = number;
        pending_ = true;
        sendAt_ = now + kSettleSeconds;
    }
    const Snapshot& State() const { return out_; }
    // Look for the driver with the next Step().
    void Retry() { retryAt_ = -1e9; }
    bool Waiting() const { return out_.Connected && pending_; }

    void Step(double now)
    {
        if (!out_.Connected && !Connect(now)) return;
        EPIPORT_STATUS s = {};
        if (port_.Status(&s) != Dev::Ok) return Lose(now);
        // The driver gives up a bypass when the battery is low. The limit that was hidden behind it goes on.
        if (!pending_ && out_.Now.Bypass && s.Policy.Mode == EPIPORT_CHARGE_NORMAL && out_.Now.LimitOn) {
            wish_ = out_.Now;
            wish_.Bypass = false;
            pending_ = true;
        }
        if (pending_ && now >= sendAt_) {
            Send(s);
            pending_ = false;
            if (port_.Status(&s) != Dev::Ok) return Lose(now);
            Adopt(s);
            out_.Handled = number_;
        } else if (!pending_) {
            Adopt(s);                           // also what another program has changed
        }
        out_.Status = s;
        // Nice to have: the battery page works without it.
        out_.Thermal = {};
        if (port_.Thermal(&out_.Thermal) != Dev::Ok) out_.Thermal = {};
        out_.Eta = eta_.Step(s, now);
        ++out_.Polls;
    }

private:
    static constexpr double kSettleSeconds = 0.35, kRetrySeconds = 3;

    bool Connect(double now)
    {
        if (now < retryAt_) return false;
        retryAt_ = now + kRetrySeconds;
        if (!port_.Open()) return false;
        EPIPORT_STATUS s = {};
        const Dev probed = port_.Probe(&s);
        out_.OldDriver = probed != Dev::Ok ? probed == Dev::Failed : s.Version != EPIPORT_VERSION;
        if (probed != Dev::Ok || out_.OldDriver) {
            port_.Close();
            return false;
        }
        out_.Connected = true;
        // Also repeats the wishes of this session for a driver that was restarted.
        if (wasConnected_) pending_ = true;
        // A limit that epiport.exe has set stays, unless the user has another one.
        if (!wish_.CurrentOn && s.Policy.MaxCurrentMa != 0) AdoptCurrent(&wish_, s);
        wish_.Bypass = wish_.Reverse = false;
        wasConnected_ = true;
        out_.UcsiFailed = (s.Blocked[EPIPORT_CAP_AUTO_ROLE] & EPIPORT_BLOCK_UCSI) != 0 && port_.StartUcsi() != Dev::Ok;
        return true;
    }
    void Lose(double now)
    {
        port_.Close();
        // Not a wish that is still on its way: that one is newer.
        if (!pending_) wish_ = out_.Now;
        out_.Connected = false;
        out_.Eta = {};
        out_.Status = {};
        out_.Thermal = {};
        retryAt_ = now + kRetrySeconds;
    }
    void Send(const EPIPORT_STATUS& s)
    {
        out_.Last = Trouble::None;
        out_.Why = Dev::Ok;
        out_.Now = wish_;                       // Adopt() corrects what the driver did not take
        // With qcpmicglink this limit is not possible, and must not keep the others from working.
        const ULONG current = wish_.CurrentOn && s.Blocked[EPIPORT_CAP_CURRENT] == 0 ? static_cast<ULONG>(wish_.CurrentMa) : 0;
        EPIPORT_CHARGE c = {EPIPORT_CHARGE_NORMAL, 0, 0, current};
        if (wish_.Bypass) c.Mode = EPIPORT_CHARGE_BYPASS;
        else if (wish_.LimitOn) c = {EPIPORT_CHARGE_LIMIT, static_cast<ULONG>(wish_.Limit), kHysteresis, current};
        if (c.Mode != s.Policy.Mode || c.LimitPct != s.Policy.LimitPct || c.HysteresisPct != s.Policy.HysteresisPct || c.MaxCurrentMa != s.Policy.MaxCurrentMa) Note(Trouble::Charge, port_.SetCharge(c));
        const EPIPORT_ROLE r = {static_cast<ULONG>(wish_.Usb), wish_.Usb == Role::Auto && wish_.HostOnly ? EPIPORT_ROLE_NO_DEVICE : 0ul};
        if (r.Mode != s.RoleMode || r.Flags != s.RoleFlags) Note(Trouble::Role, port_.SetRole(r));
        if (wish_.Reverse != ((s.Flags & EPIPORT_FLAG_REVERSE) != 0)) Note(Trouble::Reverse, port_.SetReverse(wish_.Reverse));
    }
    void Note(Trouble what, Dev result)
    {
        if (result == Dev::Ok) return;
        out_.Last = what;
        out_.Why = result;
    }
    static void AdoptCurrent(Wish* w, const EPIPORT_STATUS& s)
    {
        w->CurrentOn = s.Policy.MaxCurrentMa != 0;
        if (w->CurrentOn) w->CurrentMa = static_cast<int>(std::clamp(s.Policy.MaxCurrentMa, 500ul, 6500ul));
    }
    void Adopt(const EPIPORT_STATUS& s)
    {
        Wish& w = out_.Now;
        AdoptCurrent(&w, s);
        w.Bypass = s.Policy.Mode == EPIPORT_CHARGE_BYPASS;
        if (!w.Bypass) w.LimitOn = s.Policy.Mode == EPIPORT_CHARGE_LIMIT;
        if (s.Policy.Mode == EPIPORT_CHARGE_LIMIT) w.Limit = static_cast<int>(std::clamp(s.Policy.LimitPct, 50ul, 100ul));
        w.Usb = s.RoleMode <= EPIPORT_ROLE_DEVICE ? static_cast<Role>(s.RoleMode) : Role::Default;
        w.Reverse = (s.Flags & EPIPORT_FLAG_REVERSE) != 0;     // the driver ends it when it has to
        if (w.Usb == Role::Auto) w.HostOnly = (s.RoleFlags & EPIPORT_ROLE_NO_DEVICE) != 0;
    }

    static constexpr ULONG kHysteresis = 5;
    IPort& port_;
    Wish wish_;
    bool pending_, wasConnected_ = false;
    uint32_t number_ = 0;
    double sendAt_ = -1e9, retryAt_ = -1e9;
    Snapshot out_;
    Estimator eta_;
};

} // namespace port
} // namespace epi
