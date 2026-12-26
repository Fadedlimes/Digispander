#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

#include "Module.h"
#include "TrackSequence.h"
#include "DeviceProfile.h"

namespace expander {

class PatternSequencer {
public:
    PatternSequencer();
    ~PatternSequencer() = default;

    void prepare(double sampleRate);
    void reset();
    void setPlaying(bool p);
    bool isPlaying() const;

    void setPattern(int track, const TrackPattern& pat);
    const TrackPattern& pattern(int track) const;
    TrackPattern& pattern(int track);

    int currentStep(int track) const;
    bool hasActiveNotes(int track) const;
    void requestFlushTrack(int track);

    int processTrack(int track, double bpm, MidiEvent* out, int outCap, int frames);

private:
    struct ActiveNote {
        uint8_t note = 0;
        int64_t expirySample = 0;
        bool active = false;
    };

    std::array<TrackPattern, kNumChannels> patterns_{};
    std::array<std::shared_ptr<const TrackPattern>, kNumChannels> publishedPatterns_{};
    std::atomic<bool> playing_{false};
    double sr_ = 48000.0;

    std::array<double, kNumChannels> stepSamples_{}; // cached per-track? use global
    std::array<double, kNumChannels> stepRemaining_{};
    std::array<int, kNumChannels> stepIndex_{};
    std::array<int64_t, kNumChannels> sampleCounter_{};
    std::array<int, kNumChannels> lastEmittedStep_{};
    std::array<std::array<ActiveNote, kMaxTrackPoly>, kNumChannels> activeNotes_{};
    std::array<std::atomic<int>, kNumChannels> currentStepAtomic_{};
    std::array<std::atomic<bool>, kNumChannels> flushRequested_{};
};

}  // namespace expander
