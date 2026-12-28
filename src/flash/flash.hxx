// SPDX-License-Identifier: MIT
//
// The rear flash LED through \\.\EpiFlash. The driver has the limits, the ten-minute timer and the
// supervision; this only sends what the user wants, and tells what is really on.
#pragma once
#include "../common/boost.hxx"
#include "../ioctl/layout.hxx"
#include <algorithm>
#include <cstdint>

namespace epi {
namespace flash {

inline constexpr int kTorchMin = 10, kTorchMax = static_cast<int>(EPIFLASH_TORCH_MAX_MA), kTorchStep = 10;
inline constexpr int kPresets[] = {30, 100, 200, 300};
inline constexpr int kStrobeMa = 200, kStrobeMs = 100;
// The driver lets the LED rest for four times the length of a flash.
inline constexpr int kStrobeRestMs = 4 * kStrobeMs;

inline int RoundMa(int ma) { return std::clamp((ma + kTorchStep / 2) / kTorchStep * kTorchStep, kTorchMin, kTorchMax); }

// Not from the driver: it was not even asked, see common/boost.hxx.
inline constexpr DWORD kErrorShareOn = 0x20000001, kErrorUnsure = 0x20000002;

struct Wish {
    enum class Kind { Off, Torch, Strobe };
    Kind What = Kind::Off;
    int Ma = 100;
};

struct IFlash {                                 // each returns a Win32 error code
    virtual ~IFlash() = default;
    virtual bool Open() = 0;
    virtual void Close() = 0;
    virtual DWORD Status(EPIFLASH_STATUS* status) = 0;
    virtual DWORD Off() = 0;
    virtual DWORD Torch(int ma) = 0;
    virtual DWORD Flash(int ma, int ms) = 0;
};
class FlashDevice final : public IFlash {
public:
    ui::DeviceLink Link{EPIFLASH_USER_PATH};
    explicit FlashDevice(boost::Guard& guard) : guard_(guard) {}
    bool Open() override { return Link.Open(); }
    void Close() override { Link.Close(); }
    DWORD Status(EPIFLASH_STATUS* status) override { return Link.Read(IOCTL_EPIFLASH_STATUS, status); }
    DWORD Off() override { return Link.Call(IOCTL_EPIFLASH_OFF); }
    DWORD Torch(int ma) override { return Switch([&] { return Link.Write(IOCTL_EPIFLASH_TORCH, EPIFLASH_TORCH{static_cast<ULONG>(ma)}); }); }
    DWORD Flash(int ma, int ms) override { return Switch([&] { return Link.Write(IOCTL_EPIFLASH_FLASH, EPIFLASH_FLASH{static_cast<ULONG>(ma), static_cast<ULONG>(ms)}); }); }

private:
    template <class F> DWORD Switch(F send)
    {
        DWORD error = kErrorUnsure;
        const boost::Block block = guard_.Light([&] { error = send(); });
        return block == boost::Block::None ? error : block == boost::Block::Share ? kErrorShareOn : kErrorUnsure;
    }
    boost::Guard& guard_;
};

struct Snapshot {
    bool Connected = false;
    EPIFLASH_STATUS Status = {};
    DWORD Error = ERROR_SUCCESS;                // of the last wish
    uint32_t Handled = 0;                       // number of the last wish that was sent
    double RestUntil = 0;                       // no strobe before this time
    bool Lit() const { return Connected && Status.Mode == EPIFLASH_MODE_TORCH; }
};

class Controller {
public:
    explicit Controller(IFlash& device) : device_(device) {}
    const Snapshot& State() const { return out_; }
    void Retry() { retryAt_ = -1e9; }

    // wish: null if there is none.
    void Step(const Wish* wish, uint32_t number, double now)
    {
        if (!Connect(now)) {
            if (wish) { out_.Handled = number; out_.Error = ERROR_FILE_NOT_FOUND; }
            return;
        }
        if (wish) {
            out_.Handled = number;
            Send(*wish, now);
            if (!out_.Connected) return;
        }
        const DWORD error = device_.Status(&out_.Status);
        if (error != ERROR_SUCCESS || out_.Status.Version != EPIFLASH_VERSION) return Lose(now);
        if (wish && out_.Error == ERROR_BUSY) out_.RestUntil = now + out_.Status.RetryMs / 1000.0;
    }
    // The end of the program: a light that this program has switched on goes off.
    void Finish()
    {
        if (out_.Connected && mine_) (void)device_.Off();
        device_.Close();
        out_.Connected = false;
    }

private:
    bool Connect(double now)
    {
        if (out_.Connected) return true;
        if (now < retryAt_) return false;
        retryAt_ = now + 3;
        out_.Connected = device_.Open();
        return out_.Connected;
    }
    void Send(const Wish& wish, double now)
    {
        switch (wish.What) {
        case Wish::Kind::Torch: out_.Error = device_.Torch(RoundMa(wish.Ma)); mine_ = mine_ || out_.Error == ERROR_SUCCESS; break;
        case Wish::Kind::Strobe:
            if (now < out_.RestUntil) { out_.Error = ERROR_BUSY; return; }
            out_.Error = device_.Flash(kStrobeMa, kStrobeMs);
            if (out_.Error == ERROR_SUCCESS) { out_.RestUntil = now + (kStrobeMs + kStrobeRestMs) / 1000.0; mine_ = true; }
            break;
        default:
            out_.Error = device_.Off();
            if (out_.Error == ERROR_SUCCESS) mine_ = false;
            break;
        }
        switch (out_.Error) {                   // answers of a driver that is there
        case ERROR_SUCCESS: case ERROR_ACCESS_DENIED: case ERROR_BUSY: case ERROR_INVALID_PARAMETER: case ERROR_IO_DEVICE: case ERROR_NOT_READY: case kErrorShareOn: case kErrorUnsure: break;
        default: Lose(now); break;
        }
    }
    void Lose(double now)
    {
        device_.Close();
        out_.Connected = false;
        out_.Status = {};
        retryAt_ = now + 3;
    }

    IFlash& device_;
    Snapshot out_;
    double retryAt_ = -1e9;
    bool mine_ = false;
};

} // namespace flash
} // namespace epi
