#pragma once

#include <cstdint>

namespace expander {

// One modulation LFO. 8 normalized params (0..1):
// 0 DEST, 1 WAVE, 2 SPD, 3 MULT, 4 FADE, 5 PHASE, 6 MODE, 7 DEPTH.
// Pure C++20, no JUCE, no heap in advance()/trigger().
class ModLfo {
public:
    void prepare(double sampleRate) { sr_ = sampleRate; reset(); }
    void reset();

    void setParam(int index, double norm);
    double param(int index) const { return norm_[index]; }

    int destIndex() const;   // 0 OFF, 1..16 SYNTH, 17..24 TRK FX
    int waveIndex() const;   // 0 TRI,1 SIN,2 SQR,3 SAW,4 RMP,5 EXP,6 RND
    int multIndex() const;   // 0 FREE,1 x0.25 .. 7 x16
    int modeIndex() const;   // 0 FREE,1 TRIG,2 HOLD,3 ONE
    double depthBipolar() const { return (norm_[7] - 0.5) * 2.0; }

    void trigger();
    float advance(int numSamples, double bpm);  // returns [-1,+1]*depth, 0 if OFF

private:
    float waveValue() const;
    double norm_[8] = {0.0, 0.0, 0.5, 3.0 / 7.0, 0.5, 0.0, 0.0, 0.5};
    double sr_ = 48000.0;
    double phase_ = 0.0;
    double holdVal_ = 0.0;
    double fadeEnv_ = 1.0;
    bool oneDone_ = false;
    uint32_t rng_ = 0x9e3779b9u;
};

}  // namespace expander