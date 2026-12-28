// SPDX-License-Identifier: MIT
//
// The few numbers of the PM8350B haptics block that play_plan.hxx needs. The registers are only in the
// driver, see spacewar-haptics.
#pragma once
#include <stdint.h>

namespace epi {
namespace haptics {

inline constexpr uint32_t kLraPeriodUs = 5880;              // qcom,lra-period-us: 170 Hz
inline constexpr uint32_t kVmaxStepMv = 50;
enum Source : uint8_t { kSrcFifo = 0, kSrcDirect = 1, kSrcPattern1 = 2 };

} // namespace haptics
} // namespace epi
