#pragma once
// Minimal pure-C++17 shim for the OP-XY SDK's <opxy/audio.hpp>.
// Only the pieces the Machinedrum DSP voices use: the block size, the output
// buffer type and the per-block pitch type. No opxy::draw. MIT.
#include "opxy/types.hpp"

namespace opxy {

// Number of samples in one render() block (the SDK's fixed block size).
constexpr unsigned block_frames = 64;

// Output sample buffer (Q31), written by render().
using Output = i32*;
// Per-sample phase increment (Q32) for the block, read by render().
using Pitch = const u32*;
// The machine's eight control slots (Q31), read by render().
using Parameters = const i32*;

}  // namespace opxy