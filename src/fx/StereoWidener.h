#pragma once
// StereoWidener: Niemitalo 90-degree quadrature stereo widener.
// Applies true stereo width to a mono or stereo signal without affecting mono-sum
// energy. At width == 0.0, output is bit-identical mono (L == R == input).
// At width == 1.0, full stereo widening via 90-degree phase-shifted quadrature
// components above a configurable crossover frequency.
// All state is fixed-size scalars; prepare()/reset() only clear memory --
// process() never allocates, locks, or touches JUCE.
#pragma once
#include "Biquad.h"

namespace expander {

class StereoWidener {
public:
    StereoWidener() = default;

    void prepare(double sampleRate);
    void reset();

    // Process a mono or stereo input into stereo output.
    //   inL/inR: input buffers (can be identical for mono input).
    //   outL/outR: output buffers (can alias input for in-place processing).
    //   width: 0.0 = mono (bit-identical L/R), 1.0 = full stereo width.
    void process(float* inL, float* inR, float* outL, float* outR, int frames, double width);

private:
    double sr_ = 48000.0;

    // LR4 crossover at 220 Hz (separate Biquad instances, never shared).
    Biquad lp1_;
    Biquad lp2_;
    Biquad hp1_;
    Biquad hp2_;

    // Niemitalo 90-degree quadrature allpass chain (z^-2 sections).
    struct HilbertAllpass {
        double a = 0.0;
        double x1 = 0.0, x2 = 0.0;
        double y1 = 0.0, y2 = 0.0;
        double process(double x) {
            const double y = a * (x + y2) - x2;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
        void reset() { x1 = x2 = y1 = y2 = 0.0; }
    };

    HilbertAllpass apWidthLow_[4]; // a_m chain on low (kept mono-aligned)
    HilbertAllpass apWidthM_[4];   // a_m chain on high
    HilbertAllpass apWidthS_[4];   // a_s chain on high
    double sHiDelay_ = 0.0;        // 1-sample input delay on sHi path

    double widthSmooth_ = 0.0;     // smoothed width for zipper-free changes
    bool widthInit_ = false;       // first-call snap for immediate mono at WIDTH=0
};

}  // namespace expander
