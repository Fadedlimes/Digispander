#pragma once

#include <array>
#include <cstdint>

#include "DeviceProfile.h"

namespace expander {

struct SeqNote {
    uint8_t step = 0;       // 0..63 (up to 4 bars of 16th notes)
    uint8_t note = 60;      // MIDI pitch 0..127
    uint8_t length = 1;     // duration in 16th steps (1..64)
    uint8_t velocity = 85;  // 1..127
    bool accent = false;
    bool slide = false;
    bool active = false;
};

constexpr int kMaxSeqNotes = 128;
constexpr int kDefaultPatternSteps = 16;
constexpr int kMaxPatternSteps = 64;
constexpr int kMaxTrackPoly = 16;

struct TrackPattern {
    int numSteps = kDefaultPatternSteps;
    std::array<SeqNote, kMaxSeqNotes> notes{};

    bool addNote(uint8_t step, uint8_t pitch, uint8_t length = 1, uint8_t velocity = 85, bool accent = false, bool slide = false) {
        if (step >= numSteps) return false;
        // If (step,pitch) falls inside an existing note's span, update that note (preserve its step).
        for (auto& n : notes) {
            if (n.active && n.note == pitch && step >= n.step && step < n.step + n.length) {
                int len = length;
                if (len < 1) len = 1;
                const int maxLen = numSteps - n.step;
                if (len > maxLen) len = maxLen;
                // clamp so it doesn't overlap the next later note on same pitch
                for (const auto& n2 : notes) {
                    if (n2.active && n2.note == pitch && n2.step > n.step && n.step + len > n2.step) {
                        len = n2.step - n.step;
                    }
                }
                if (len < 1) len = 1;
                int vel = velocity;
                if (vel < 1) vel = 1;
                if (vel > 127) vel = 127;
                n.length = static_cast<uint8_t>(len);
                n.velocity = static_cast<uint8_t>(vel);
                n.accent = accent;
                n.slide = slide;
                n.active = true;
                return true;
            }
        }
        int len = length;
        if (len < 1) len = 1;
        const int maxLen = numSteps - step;
        if (len > maxLen) len = maxLen;
        if (len < 1) return false;
        // clamp so step+len never overlaps the next later active note on same pitch
        for (const auto& n : notes) {
            if (n.active && n.note == pitch && n.step > step && step + len > n.step) {
                len = n.step - step;
            }
        }
        if (len < 1) return false;
        int vel = velocity;
        if (vel < 1) vel = 1;
        if (vel > 127) vel = 127;

        for (auto& n : notes) {
            if (n.active && n.step == step && n.note == pitch) {
                n.length = static_cast<uint8_t>(len);
                n.velocity = static_cast<uint8_t>(vel);
                n.accent = accent;
                n.slide = slide;
                n.active = true;
                return true;
            }
        }
        for (auto& n : notes) {
            if (!n.active) {
                n.step = step;
                n.note = pitch;
                n.length = static_cast<uint8_t>(len);
                n.velocity = static_cast<uint8_t>(vel);
                n.accent = accent;
                n.slide = slide;
                n.active = true;
                return true;
            }
        }
        return false;
    }

    bool removeNote(uint8_t step, uint8_t pitch) {
        for (auto& n : notes) {
            if (n.active && n.step == step && n.note == pitch) {
                n.active = false;
                return true;
            }
        }
        return false;
    }

    void clear() {
        for (auto& n : notes) n.active = false;
    }

    int activeNoteCount() const {
        int c = 0;
        for (const auto& n : notes) if (n.active) ++c;
        return c;
    }
};

}  // namespace expander
