#include "ModLfo.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

namespace {
constexpr double kTwoPi = 6.283185307179586;
const double kMult[8] = {0.0, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0};
}  // namespace

void ModLfo::reset() {
    phase_ = norm_[5];
    oneDone_ = false;
    fadeEnv_ = (norm_[4] > 0.5) ? 0.0 : 1.0;
    holdVal_ = (modeIndex() == 2) ? waveValue() : 0.0;
}

void ModLfo::setParam(int index, double norm) {
    if (index < 0 || index >= 8) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 4 && std::fabs(norm_[4] - 0.5) < 0.006) fadeEnv_ = 1.0;
    if (index == 6) {
        const int m = choiceIndex(4, norm_[6]);
        if (m == 2) holdVal_ = waveValue();
    }
}

int ModLfo::destIndex() const { return choiceIndex(25, norm_[0]); }
int ModLfo::waveIndex() const { return choiceIndex(7, norm_[1]); }
int ModLfo::multIndex() const { return choiceIndex(8, norm_[3]); }
int ModLfo::modeIndex() const { return choiceIndex(4, norm_[6]); }

float ModLfo::waveValue() const {
    switch (waveIndex()) {
        case 1: return static_cast<float>(std::sin(kTwoPi * phase_));
        case 2: return phase_ < 0.5 ? 1.0f : -1.0f;
        case 3: return static_cast<float>(1.0 - 2.0 * phase_);   // SAW down
        case 4: return static_cast<float>(2.0 * phase_ - 1.0);   // RMP up
        case 5: {                                                 // EXP
            const double e = (std::exp(4.0 * phase_) - 1.0) / (std::exp(4.0) - 1.0);
            return static_cast<float>(e * 2.0 - 1.0);
        }
        case 6: return static_cast<float>(holdVal_);              // RND (S&H)
        default: {                                              // TRI: 0 -> +1 -> 0 -> -1 -> 0
            double p = phase_ - std::floor(phase_);
            if (p < 0.25) return static_cast<float>(p * 4.0);
            if (p < 0.75) return static_cast<float>(2.0 - p * 4.0);
            return static_cast<float>(p * 4.0 - 4.0);
        }
    }
}

void ModLfo::trigger() {
    const int m = modeIndex();
    if (m == 0) return;  // FREE: run continuously, never reset on NoteOn
    if (m == 2) {        // HOLD: latch a sample, keep phase running
        holdVal_ = waveValue();
        fadeEnv_ = (norm_[4] > 0.5) ? 0.0 : 1.0;
        return;
    }
    // TRIG / ONE: restart phase + fade on NoteOn
    phase_ = norm_[5];
    oneDone_ = false;
    fadeEnv_ = (norm_[4] > 0.5) ? 0.0 : 1.0;
}

float ModLfo::advance(int numSamples, double bpm) {
    if (destIndex() == 0) return 0.0f;
    const double depth = depthBipolar();
    if (std::fabs(depth) < 1e-5) return 0.0f;
    if (modeIndex() == 3 && oneDone_) return 0.0f;

    const double spd = norm_[2];
    const int mi = multIndex();
    double freq;
    if (mi == 0) freq = 0.05 * std::pow(400.0, spd);  // FREE 0.05..20 Hz
    else freq = (bpm / 60.0) * kMult[mi] * std::pow(2.0, (spd - 0.5) * 4.0) / 4.0;

    const double dt = static_cast<double>(numSamples) / sr_;
    phase_ += freq * dt;
    while (phase_ >= 1.0) {
        phase_ -= 1.0;
        if (waveIndex() == 6) {  // RND new value per wrap
            rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
            holdVal_ = (static_cast<double>(rng_ & 0xFFFFFFu) / 0x1000000u) * 2.0 - 1.0;
        }
        if (modeIndex() == 3) { oneDone_ = true; break; }
    }

    if (modeIndex() == 2) {  // HOLD: update fadeEnv first
        const double fade = norm_[4];
        if (modeIndex() == 0) fadeEnv_ = 1.0;
        else if (std::fabs(fade - 0.5) < 0.006) fadeEnv_ = 1.0;
        else if (fade < 0.5) fadeEnv_ = std::max(0.0, fadeEnv_ - dt * (0.5 - fade) * 8.0);
        else if (fade > 0.5) fadeEnv_ = std::min(1.0, fadeEnv_ + dt * (fade - 0.5) * 8.0);
        return static_cast<float>(holdVal_ * depth * fadeEnv_);
    }

    const double fade = norm_[4];
    if (modeIndex() == 0) {
        fadeEnv_ = 1.0;
    } else {
        if (std::fabs(fade - 0.5) < 0.006) fadeEnv_ = 1.0;
        else if (fade < 0.5) fadeEnv_ = std::max(0.0, fadeEnv_ - dt * (0.5 - fade) * 8.0);
        else if (fade > 0.5) fadeEnv_ = std::min(1.0, fadeEnv_ + dt * (fade - 0.5) * 8.0);
    }

    const float v = waveValue() * static_cast<float>(depth * fadeEnv_);
    return std::clamp(v, -1.0f, 1.0f);
}

}  // namespace expander