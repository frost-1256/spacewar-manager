// SPDX-License-Identifier: MIT
//
// Awinic AW21018 register map and the Glyph wiring of the Nothing Phone (1).
// The sources of the numbers are in AW21018_HW_SPEC.md of spacewar-glyph.
#pragma once
#if defined(_KERNEL_MODE)
// The kernel CRT has no <stdint.h>, and the compiler's one clashes with it.
typedef unsigned char uint8_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
#else
#include <stdint.h>
#endif

namespace epi {
namespace glyph {

constexpr uint8_t kAwAddress = 0x20;            // AD0 = AD1 = GND
constexpr uint8_t kAwChipId = 0x02;             // read from RESET
constexpr uint32_t kChannels = 18;
constexpr uint16_t kMaxLevel = 4095;            // 12-bit PWM

constexpr uint8_t kRegGcr = 0x20;
constexpr uint8_t kRegBrFirst = 0x21;           // BR00L, BR00H, BR01L, ... BR17H = 0x44
constexpr uint8_t kRegUpdate = 0x45;            // write 00h: latch BR and SL
constexpr uint8_t kRegSlFirst = 0x46;           // SL00..SL17 = 0x57
constexpr uint8_t kRegGccr = 0x58;
constexpr uint8_t kRegOsdcr = 0x5A;
constexpr uint8_t kRegOtcr = 0x5E;
constexpr uint8_t kRegUvcr = 0x60;
constexpr uint8_t kRegGcr2 = 0x61;
constexpr uint8_t kRegGcr3 = 0x62;
constexpr uint8_t kRegReset = 0x70;             // write 00h: software reset, read: chip ID

constexpr uint8_t kGcrChipEn = 1u << 0;
constexpr uint8_t kGcrPwm12Bit = 2u << 1;       // stock br_res = 3
constexpr uint8_t kGcrOsc16MHz = 0u << 4;       // stock osc_clk = 1
constexpr uint8_t kGcrAutoPowerSave = 1u << 7;
constexpr uint8_t kGcrRun = kGcrAutoPowerSave | kGcrOsc16MHz | kGcrPwm12Bit | kGcrChipEn;
static_assert(kGcrRun == 0x85, "GCR");

constexpr uint8_t BrLow(uint32_t channel) { return static_cast<uint8_t>(kRegBrFirst + 2 * channel); }
constexpr uint8_t SlReg(uint32_t channel) { return static_cast<uint8_t>(kRegSlFirst + channel); }
static_assert(BrLow(17) + 1 == 0x44 && SlReg(17) == 0x57, "register layout");
static_assert(BrLow(kChannels) == kRegUpdate && SlReg(kChannels) == kRegGccr, "blocks are contiguous");

// GCCR. Stock uses 0x20 (device tree) on the first prototype boards and 0xA0 on all later ones.
constexpr uint32_t kGlobalCurrentDefault = 0xA0;
constexpr uint32_t kGlobalCurrentMax = 0xA0;
constexpr uint8_t ClampGlobalCurrent(uint32_t value)
{
    return static_cast<uint8_t>(value > kGlobalCurrentMax ? kGlobalCurrentMax : value);
}
constexpr uint16_t ClampLevel(uint32_t value)
{
    return static_cast<uint16_t>(value > kMaxLevel ? kMaxLevel : value);
}

// Per-channel DC scaling of the stock kernel for every board after the first prototype.
// Channels 5 and 17 have no LED and stay at zero current.
constexpr uint8_t kScaling[kChannels] = {
    0x50, 0xBD, 0xBD, 0xBF, 0xBF, 0x00, 0xE9, 0x07, 0x07,
    0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x2A, 0x00,
};

// The current of an LED is proportional to GCCR * SL. No channel may get more than stock gives it,
// so its largest scaling depends on the global current: a lower current leaves room for finer steps.
constexpr uint8_t MaxScaling(uint32_t channel, uint32_t globalCurrent)
{
    const uint32_t stock = kGlobalCurrentMax * kScaling[channel];
    const uint32_t limit = globalCurrent == 0 ? (stock == 0 ? 0u : 255u) : stock / globalCurrent;
    return static_cast<uint8_t>(limit > 255 ? 255u : limit);
}

// ---------------------------------------------------------------------------------------
// Zones. The lamp order is ArrayIndex of Nothing's Glyph Developer Kit for the Phone (1).
// Channel n of this driver is LED n+1 of the data sheet and of the stock kernel.
// ---------------------------------------------------------------------------------------
constexpr uint32_t kLamps = 15;
enum LampIndex : uint32_t { kLampCamera = 0, kLampDiagonal = 1, kLampRing = 2, kLampDot = 6, kLampBar = 7 };
constexpr uint32_t kRingLamps = 4;
constexpr uint32_t kBarLamps = 8;

struct Lamp {
    uint8_t Channel;
    int32_t X, Y;       // micrometers from the top left corner, looking at the back of the phone
};

// Which channel is where: checked on a Nothing Phone (1) on 2026-12-28, zone by zone. EpiGlyph up to
// 1.0.0.3 and EpiGlyph Studio up to 1.0.0.5 have the ring turned by 180 degrees and the bar upside down.
// Everything here takes the place of a channel from this table.
// Positions are measured in Nothing's product image (0.3185 mm per pixel), about +-2 mm.
constexpr Lamp kLampMap[kLamps] = {
    {6, 13700, 21000},                                                              // A1 camera
    {0, 58000, 18500},                                                              // B1 diagonal
    {3, 56400, 42000}, {4, 18200, 43600}, {1, 8600, 103200}, {2, 65000, 107300},    // C1..C4 ring
    {15, 37900, 151600},                                                            // E1 dot
    {7, 37900, 145700}, {14, 37900, 143400}, {13, 37900, 141100}, {9, 37900, 138800},  // D1_1 (bottom, at the USB-C port)
    {11, 37900, 136400}, {8, 37900, 134100}, {10, 37900, 131800}, {12, 37900, 129500}, // .. D1_8 (top, at the ring)
};

constexpr uint32_t kDeviceWidthUm = 75800;
constexpr uint32_t kDeviceHeightUm = 159200;
constexpr uint32_t kDeviceDepthUm = 8300;

constexpr uint32_t kChannelRed = 16;            // red recording light, not a lamp

constexpr uint32_t LampMask(uint32_t first, uint32_t count)
{
    uint32_t mask = 0;
    for (uint32_t i = first; i < first + count; ++i) mask |= 1u << kLampMap[i].Channel;
    return mask;
}
constexpr uint32_t kMaskCamera = LampMask(kLampCamera, 1);
constexpr uint32_t kMaskDiagonal = LampMask(kLampDiagonal, 1);
constexpr uint32_t kMaskRing = LampMask(kLampRing, kRingLamps);
constexpr uint32_t kMaskBar = LampMask(kLampBar, kBarLamps);
constexpr uint32_t kMaskDot = LampMask(kLampDot, 1);
constexpr uint32_t kMaskWhite = LampMask(0, kLamps);
constexpr uint32_t kMaskRed = 1u << kChannelRed;
constexpr uint32_t kMaskChannels = (1u << kChannels) - 1;
constexpr uint32_t kMaskUnused = (1u << 5) | (1u << 17);
static_assert(kMaskWhite == 0x0FFDF, "stock 'all white': LED 1..16 without LED 6");
static_assert((kMaskWhite | kMaskRed | kMaskUnused) == kMaskChannels, "every channel is accounted for");

} // namespace glyph
} // namespace epi
