#pragma once
// Minimal pure-C++17 shim for the OP-XY SDK's <opxy/types.hpp>.
// Vendored with the OP-XY-MNMD Machinedrum DSP (MIT). See THIRD_PARTY_NOTICES.md.
#include <cstdint>

#if defined(_MSC_VER)
#define MD_NOINLINE __declspec(noinline)
#else
#define MD_NOINLINE __attribute__((noinline))
#endif

namespace opxy {
using i8 = std::int8_t;
using u8 = std::uint8_t;
using i16 = std::int16_t;
using u16 = std::uint16_t;
using i32 = std::int32_t;
using u32 = std::uint32_t;
using i64 = std::int64_t;
using u64 = std::uint64_t;
}  // namespace opxy