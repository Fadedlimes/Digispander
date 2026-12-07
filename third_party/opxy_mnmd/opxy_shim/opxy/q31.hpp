#pragma once
// Minimal pure-C++17 shim for the OP-XY SDK's <opxy/q31.hpp>.
// Q31 fixed-point helpers with fully-defined (unsigned-cast) arithmetic so
// MSVC and UBSan are clean. Vendored with the OP-XY-MNMD DSP (MIT).
#include "opxy/types.hpp"

namespace opxy {
namespace q31 {

constexpr i32 maximum = 0x7fffffff;   // 0.99999... in Q31

// Q31 multiply: (a * b) / 2^31, computed in 64 bits (no overflow, no UB).
inline i32 multiply(i32 a, i32 b) {
    return static_cast<i32>((static_cast<i64>(a) * static_cast<i64>(b)) >> 31);
}

// Half, arithmetic (floor) shift; defined for negatives on all targets.
inline i32 half(i32 a) { return a >> 1; }

// Saturating add to the Q31 range [-maximum, +maximum].
inline i32 add(i32 a, i32 b) {
    const i64 s = static_cast<i64>(a) + static_cast<i64>(b);
    if (s > maximum) return maximum;
    if (s < -maximum) return -maximum;
    return static_cast<i32>(s);
}

}  // namespace q31
}  // namespace opxy