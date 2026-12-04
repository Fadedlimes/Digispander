#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace expander {

// Convert a 24-PPQN tick interval (ms) to BPM. Returns 0 for implausible intervals.
inline double midiClockBpm(double intervalMs) {
    if (intervalMs <= 0.5 || intervalMs >= 500.0) return 0.0;
    return std::clamp(2500.0 / intervalMs, 40.0, 240.0);  // 60 / (24 * dt/1000)
}

// Shared, lock-free MIDI-clock state written by the MIDI input thread
// (MidiInputRouter) and read by the audio thread (Arpeggiator). 24 PPQN.
// All timing is driven by explicit timestamps so tests are fully deterministic
// (no wall-clock sleeps); live hardware uses onTick() -> steady_clock::now().
struct MidiClockState {
    std::atomic<double> bpm{0.0};        // smoothed external tempo (0 = none yet)
    std::atomic<int64_t> lastTickMs{0};  // ms of the last 0xF8 tick
    std::atomic<int> active{0};          // 1 while clock is flowing
    std::atomic<uint32_t> resetSeq{0};   // bumped on 0xFA (Start) to reset arp phase

    // Interval smoothing (only touched on the MIDI thread; not atomic).
    double lastTickSec_ = 0.0;
    double intervalSec_ = 0.0;

    void onTickAt(double nowSeconds) {
        if (lastTickSec_ > 0.0) {
            const double dt = nowSeconds - lastTickSec_;
            if (dt > 0.0005 && dt < 0.5) {
                intervalSec_ = (intervalSec_ <= 0.0) ? dt : (0.9 * intervalSec_ + 0.1 * dt);
                const double b = 60.0 / (24.0 * intervalSec_);
                bpm.store(std::clamp(b, 40.0, 240.0), std::memory_order_relaxed);
            }
        }
        lastTickSec_ = nowSeconds;
        lastTickMs.store(static_cast<int64_t>(nowSeconds * 1000.0), std::memory_order_relaxed);
        active.store(1, std::memory_order_relaxed);
    }

    void onTick() {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        onTickAt(std::chrono::duration<double>(now).count());
    }

    bool isActive(double nowSeconds) const {
        if (active.load(std::memory_order_relaxed) == 0) return false;
        const int64_t nowMs = static_cast<int64_t>(nowSeconds * 1000.0);
        const int64_t last = lastTickMs.load(std::memory_order_relaxed);
        return (nowMs - last) < 1000;
    }

    void start() { resetSeq.fetch_add(1, std::memory_order_relaxed); }
    void stop() { active.store(0, std::memory_order_relaxed); }
};

// Single shared instance (C++17 inline variable).
inline MidiClockState g_midiClock;

}  // namespace expander