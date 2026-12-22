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
    std::atomic<uint64_t> tickCount{0};     // total ticks since last Start

    // Interval smoothing (only touched on the MIDI thread; not atomic).
    // Jitter-resistant estimator: fixed 48-interval ring (2 beats at 24 PPQN),
    // single-tick USB batching outliers rejected unless 6+ consecutive ticks
    // agree on a new tempo (fast re-lock), smoothed interval = trimmed mean
    // (middle 50%) of the window fed through a tight slew smoother. All state
    // is fixed-size, allocation-free, and only touched on the MIDI thread.
    double lastTickSec_ = 0.0;
    double intervalSec_ = 0.0;

    static constexpr int kWindowSize = 48;
    static constexpr int kPendingRelock = 6;
    double window_[kWindowSize] = {};
    double sorted_[kWindowSize] = {};
    int windowHead_ = 0;
    int windowCount_ = 0;
    double pending_[kPendingRelock] = {};
    double pendingSum_ = 0.0;
    int pendingCount_ = 0;

    // Double-stop (two 0xFC within 500 ms) detection, written on the MIDI
    // thread via stopAt(); polled lock-free by the audio thread.
    double lastStopSec_ = 0.0;
    std::atomic<uint32_t> doubleStopSeq{0};
    std::atomic<double> doubleStopSec_{0.0};

    void resetWindow() {
        windowHead_ = 0;
        windowCount_ = 0;
        pendingCount_ = 0;
        pendingSum_ = 0.0;
        intervalSec_ = 0.0;
        lastTickSec_ = 0.0;
    }

    void pushWindow(double dt) {
        window_[static_cast<size_t>(windowHead_)] = dt;
        windowHead_ = (windowHead_ + 1) % kWindowSize;
        if (windowCount_ < kWindowSize) ++windowCount_;
    }

    // Trimmed mean (middle 50%) of the active window; 0 if empty.
    double trimmedMean() {
        const int n = windowCount_;
        if (n <= 0) return 0.0;
        for (int i = 0; i < n; ++i) sorted_[static_cast<size_t>(i)] = window_[static_cast<size_t>(i)];
        std::sort(sorted_, sorted_ + n);
        if (n < 4) {
            double sum = 0.0;
            for (int i = 0; i < n; ++i) sum += sorted_[static_cast<size_t>(i)];
            return sum / static_cast<double>(n);
        }
        const int trim = n / 4;
        double sum = 0.0;
        for (int i = trim; i < n - trim; ++i) sum += sorted_[static_cast<size_t>(i)];
        return sum / static_cast<double>(n - 2 * trim);
    }

    void publishFromWindow(bool slew) {
        const double target = trimmedMean();
        if (target <= 0.0) return;
        if (intervalSec_ <= 0.0 || !slew) intervalSec_ = target;
        else intervalSec_ += 0.30 * (target - intervalSec_);  // tight PLL-style slew
        const double b = 60.0 / (24.0 * intervalSec_);
        bpm.store(std::clamp(b, 40.0, 240.0), std::memory_order_relaxed);
    }

    void onTickAt(double nowSeconds) {
        if (lastTickSec_ > 0.0) {
            const double dt = nowSeconds - lastTickSec_;
            if (dt > 0.0005 && dt < 0.5) {
                bool accept = true;
                if (windowCount_ >= 8 && intervalSec_ > 0.0) {
                    // Reject single-tick USB batching/delay outliers. The 4 ms
                    // absolute floor keeps +/-3 ms jitter acceptable at high BPM
                    // (where it exceeds 20% of a short interval).
                    const double threshold = std::max(0.20, 0.004 / intervalSec_);
                    if (std::fabs(dt - intervalSec_) / intervalSec_ > threshold) {
                        if (pendingCount_ > 0) {
                            const double pm = pendingSum_ / static_cast<double>(pendingCount_);
                            if (!(pm > 0.0 && std::fabs(dt - pm) <= std::max(0.25 * pm, 0.004))) {
                                pendingCount_ = 0;
                                pendingSum_ = 0.0;
                            }
                        }
                        if (pendingCount_ < kPendingRelock) {
                            pending_[static_cast<size_t>(pendingCount_++)] = dt;
                            pendingSum_ += dt;
                        }
                        if (pendingCount_ >= kPendingRelock) {
                            // 6+ consecutive agreeing ticks: re-lock quickly.
                            windowCount_ = 0;
                            windowHead_ = 0;
                            for (int i = 0; i < pendingCount_; ++i) pushWindow(pending_[static_cast<size_t>(i)]);
                            pendingCount_ = 0;
                            pendingSum_ = 0.0;
                            publishFromWindow(false);
                        }
                        accept = false;
                    }
                }
                if (accept) {
                    pendingCount_ = 0;
                    pendingSum_ = 0.0;
                    pushWindow(dt);
                    publishFromWindow(windowCount_ > 8);
                }
            } else if (dt >= 0.5 || dt < 0.0) {
                // Pause (>= 0.5 s) or time went backwards: drop all history
                // so no stale interval survives. Implausibly short intervals
                // (0 < dt <= 0.5 ms, USB duplicate/batched tick) are simply
                // ignored above without disturbing the lock.
                resetWindow();
            }
        }
        lastTickSec_ = nowSeconds;
        lastTickMs.store(static_cast<int64_t>(nowSeconds * 1000.0), std::memory_order_relaxed);
        tickCount.fetch_add(1, std::memory_order_relaxed);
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

    // True when a clock tick arrived within the last second (wall clock).
    // UI should poll this instead of the raw `active` flag so a disconnected
    // cable does not leave a stale "CLK" readout.
    bool isActiveNow() const {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return isActive(std::chrono::duration<double>(now).count());
    }

    void start() { resetSeq.fetch_add(1, std::memory_order_relaxed); tickCount.store(0, std::memory_order_relaxed); }

    void stopAt(double nowSeconds) {
        const double prev = lastStopSec_;
        if (prev > 0.0 && nowSeconds > prev && (nowSeconds - prev) < 0.5) {
            doubleStopSec_.store(nowSeconds, std::memory_order_relaxed);
            doubleStopSeq.fetch_add(1, std::memory_order_relaxed);
        }
        lastStopSec_ = nowSeconds;
        resetWindow();
        active.store(0, std::memory_order_relaxed);
    }

    void stop() {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        stopAt(std::chrono::duration<double>(now).count());
    }
};

// Single shared instance (C++17 inline variable).
inline MidiClockState g_midiClock;

}  // namespace expander