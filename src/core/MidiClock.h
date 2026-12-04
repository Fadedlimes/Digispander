#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

namespace expander {

// Convert a 24-PPQN tick interval (ms) to BPM. Returns 0 for implausible intervals.
inline double midiClockBpm(double intervalMs) {
    if (intervalMs <= 0.5 || intervalMs >= 500.0) return 0.0;
    return std::clamp(2500.0 / intervalMs, 40.0, 240.0);  // 60 / (24 * dt/1000)
}

// Shared, lock-free MIDI-clock state written by the MIDI input thread
// (MidiInputRouter) and read by the audio thread (Arpeggiator). 24 PPQN.
struct MidiClockState {
    std::atomic<double> bpm{0.0};        // smoothed external tempo (0 = none yet)
    std::atomic<int64_t> lastTickMs{0};  // steady_clock ms of the last 0xF8 tick
    std::atomic<int> active{0};          // 1 while clock is flowing
    std::atomic<uint32_t> resetSeq{0};   // bumped on 0xFA (Start) to reset arp phase
};

// Single shared instance (C++17 inline variable).
inline MidiClockState g_midiClock;

}  // namespace expander