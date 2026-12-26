#include "PatternSequencer.h"

#include <algorithm>
#include <cmath>

namespace expander {

PatternSequencer::PatternSequencer() {
    for (int i = 0; i < kNumChannels; ++i) {
        currentStepAtomic_[static_cast<size_t>(i)].store(0, std::memory_order_relaxed);
        lastEmittedStep_[static_cast<size_t>(i)] = -1;
        flushRequested_[static_cast<size_t>(i)].store(false, std::memory_order_relaxed);
        publishedPatterns_[static_cast<size_t>(i)] = std::make_shared<const TrackPattern>(patterns_[static_cast<size_t>(i)]);
    }
}

void PatternSequencer::prepare(double sampleRate) {
    sr_ = sampleRate;
    reset();
}

void PatternSequencer::reset() {
    for (int t = 0; t < kNumChannels; ++t) {
        stepRemaining_[static_cast<size_t>(t)] = 0.0;
        stepIndex_[static_cast<size_t>(t)] = 0;
        sampleCounter_[static_cast<size_t>(t)] = 0;
        lastEmittedStep_[static_cast<size_t>(t)] = -1;
        currentStepAtomic_[static_cast<size_t>(t)].store(0, std::memory_order_relaxed);
        flushRequested_[static_cast<size_t>(t)].store(false, std::memory_order_relaxed);
        publishedPatterns_[static_cast<size_t>(t)] = std::make_shared<const TrackPattern>(patterns_[static_cast<size_t>(t)]);
        for (int s = 0; s < kMaxTrackPoly; ++s) {
            activeNotes_[static_cast<size_t>(t)][static_cast<size_t>(s)].active = false;
        }
    }
}

void PatternSequencer::setPlaying(bool p) {
    playing_.store(p, std::memory_order_relaxed);
}

bool PatternSequencer::isPlaying() const {
    return playing_.load(std::memory_order_relaxed);
}

void PatternSequencer::setPattern(int track, const TrackPattern& pat) {
    if (track < 0 || track >= kNumChannels) return;
    bool needFlush = (pat.activeNoteCount() == 0);
    for (int s = 0; s < kMaxTrackPoly; ++s) {
        const ActiveNote& an = activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(s)];
        if (!an.active) continue;
        bool found = false;
        for (const auto& n : pat.notes) {
            if (n.active && n.note == an.note) { found = true; break; }
        }
        if (!found) { needFlush = true; break; }
    }
    if (needFlush) flushRequested_[static_cast<size_t>(track)].store(true, std::memory_order_release);
    patterns_[static_cast<size_t>(track)] = pat;
    std::atomic_store(&publishedPatterns_[static_cast<size_t>(track)], std::make_shared<const TrackPattern>(pat));
}

const TrackPattern& PatternSequencer::pattern(int track) const {
    if (track < 0 || track >= kNumChannels) track = 0;
    return patterns_[static_cast<size_t>(track)];
}

TrackPattern& PatternSequencer::pattern(int track) {
    if (track < 0 || track >= kNumChannels) track = 0;
    return patterns_[static_cast<size_t>(track)];
}

int PatternSequencer::currentStep(int track) const {
    if (track < 0 || track >= kNumChannels) track = 0;
    return currentStepAtomic_[static_cast<size_t>(track)].load(std::memory_order_relaxed);
}

bool PatternSequencer::hasActiveNotes(int track) const {
    if (track < 0 || track >= kNumChannels) track = 0;
    for (int s = 0; s < kMaxTrackPoly; ++s) {
        if (activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(s)].active) return true;
    }
    return false;
}

void PatternSequencer::requestFlushTrack(int track) {
    if (track < 0 || track >= kNumChannels) return;
    flushRequested_[static_cast<size_t>(track)].store(true, std::memory_order_release);
}

int PatternSequencer::processTrack(int track, double bpm, MidiEvent* out, int outCap, int frames) {
    if (track < 0 || track >= kNumChannels) return 0;
    if (out == nullptr || outCap <= 0 || frames <= 0) return 0;

    auto patPtr = std::atomic_load(&publishedPatterns_[static_cast<size_t>(track)]);
    if (!patPtr) patPtr = std::make_shared<const TrackPattern>(patterns_[static_cast<size_t>(track)]);
    const TrackPattern& pat = *patPtr;
    if (pat.numSteps <= 0) return 0;
    const int numSteps = pat.numSteps;

    double stepSamples = (15.0 / std::max(20.0, bpm)) * sr_;
    if (stepSamples < 1.0) stepSamples = 1.0;

    int count = 0;
    auto emit = [&](MidiEvent::Type t, int note, int vel, int off) {
        if (count < outCap) {
            out[count].type = t;
            out[count].channel = track;
            out[count].a = note;
            out[count].b = vel;
            out[count].value = 0.0;
            out[count].sampleOffset = off;
            ++count;
        }
    };

    // Stopped: flush all sounding notes and reset timing.
    if (!playing_.load(std::memory_order_relaxed)) {
        for (int s = 0; s < kMaxTrackPoly; ++s) {
            ActiveNote& an = activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(s)];
            if (an.active) {
                emit(MidiEvent::NoteOff, an.note, 0, 0);
                an.active = false;
            }
        }
        stepRemaining_[static_cast<size_t>(track)] = 0.0;
        stepIndex_[static_cast<size_t>(track)] = 0;
        sampleCounter_[static_cast<size_t>(track)] = 0;
        lastEmittedStep_[static_cast<size_t>(track)] = -1;
        currentStepAtomic_[static_cast<size_t>(track)].store(0, std::memory_order_relaxed);
        return count;
    }

    // Flush pitches no longer present in the pattern.
    if (flushRequested_[static_cast<size_t>(track)].exchange(false, std::memory_order_acq_rel)) {
        for (int s = 0; s < kMaxTrackPoly; ++s) {
            ActiveNote& an = activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(s)];
            if (!an.active) continue;
            bool stillInPat = false;
            for (const auto& n : pat.notes) {
                if (n.active && n.note == an.note) { stillInPat = true; break; }
            }
            if (!stillInPat) {
                emit(MidiEvent::NoteOff, an.note, 0, 0);
                an.active = false;
            }
        }
    }

    const int64_t baseSample = sampleCounter_[static_cast<size_t>(track)];

    for (int i = 0; i < frames; ++i) {
        // Process expirations BEFORE emitting new NoteOns.
        for (int s = 0; s < kMaxTrackPoly; ++s) {
            ActiveNote& an = activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(s)];
            if (an.active && an.expirySample <= baseSample + i) {
                emit(MidiEvent::NoteOff, an.note, 0, i);
                an.active = false;
            }
        }

        if (stepRemaining_[static_cast<size_t>(track)] <= 0.0) {
            stepRemaining_[static_cast<size_t>(track)] += stepSamples;
            const int curStep = stepIndex_[static_cast<size_t>(track)] % numSteps;

            for (int n = 0; n < kMaxSeqNotes; ++n) {
                const SeqNote& sn = pat.notes[static_cast<size_t>(n)];
                if (!sn.active) continue;
                if (sn.step != curStep) continue;

                const int emitVel = sn.accent ? std::max<int>(sn.velocity, 115) : std::min<int>(sn.velocity, 99);
                emit(MidiEvent::NoteOn, sn.note, emitVel, i);

                int slot = -1;
                for (int s = 0; s < kMaxTrackPoly; ++s) {
                    if (!activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(s)].active) {
                        slot = s;
                        break;
                    }
                }
                if (slot >= 0) {
                    const int fullDur = std::max(1, static_cast<int>(std::lround(static_cast<double>(sn.length) * stepSamples)));
                    int dur = fullDur;
                    // Find nearest same-pitch future note for clamping.
                    int nearestCand = 0;
                    bool hasFutureSame = false;
                    for (int m = 0; m < kMaxSeqNotes; ++m) {
                        const SeqNote& sn2 = pat.notes[static_cast<size_t>(m)];
                        if (!sn2.active) continue;
                        if (sn2.note != sn.note) continue;
                        if (sn2.step == sn.step) continue;
                        int deltaSteps = (sn2.step - sn.step + numSteps) % numSteps;
                        if (deltaSteps <= 0) continue;
                        if (deltaSteps <= sn.length) {
                            int cand = static_cast<int>(std::lround(static_cast<double>(deltaSteps) * stepSamples));
                            if (!hasFutureSame || cand < nearestCand) {
                                nearestCand = cand;
                                hasFutureSame = true;
                            }
                        }
                    }
                    if (sn.slide) {
                        dur = fullDur + std::max(16, static_cast<int>(stepSamples * 0.25));
                        if (hasFutureSame && nearestCand >= 1) {
                            if (dur >= nearestCand) dur = nearestCand - 1;
                        }
                    } else {
                        dur = std::max(1, fullDur - std::max(8, static_cast<int>(stepSamples * 0.12)));
                        if (hasFutureSame && nearestCand >= 1) {
                            if (dur >= nearestCand) dur = nearestCand - 1;
                        }
                    }
                    if (dur < 1) dur = 1;

                    activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(slot)].note = sn.note;
                    activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(slot)].expirySample = baseSample + i + dur;
                    activeNotes_[static_cast<size_t>(track)][static_cast<size_t>(slot)].active = true;
                }
            }

            lastEmittedStep_[static_cast<size_t>(track)] = curStep;
            currentStepAtomic_[static_cast<size_t>(track)].store(curStep, std::memory_order_relaxed);
        }

        stepRemaining_[static_cast<size_t>(track)] -= 1.0;
        if (stepRemaining_[static_cast<size_t>(track)] <= 0.0) {
            stepIndex_[static_cast<size_t>(track)] = (stepIndex_[static_cast<size_t>(track)] + 1) % numSteps;
        }
    }

    sampleCounter_[static_cast<size_t>(track)] += frames;

    int cs = lastEmittedStep_[static_cast<size_t>(track)];
    if (cs < 0) cs = 0;
    currentStepAtomic_[static_cast<size_t>(track)].store(cs, std::memory_order_relaxed);

    return count;
}

}  // namespace expander
