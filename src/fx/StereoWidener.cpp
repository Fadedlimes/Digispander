#include "StereoWidener.h"

#include <algorithm>
#include <cmath>

namespace expander {

namespace {
constexpr double kTwoPi = 6.283185307179586476924;
constexpr double kWidthCrossoverHz = 220.0;  // stereo width applied above this freq

// Niemitalo 90-degree quadrature allpass coefficient for a given frequency.
double widthAllpassCoeff(double sr, double freq) {
    const double w = kTwoPi * freq / sr;
    const double t = std::tan(w * 0.5);
    return (1.0 - t) / (1.0 + t);
}

}  // namespace

void StereoWidener::prepare(double sampleRate) {
    sr_ = sampleRate;
    reset();
}

void StereoWidener::reset() {
    lp1_.setLowpass(sr_, kWidthCrossoverHz, 0.70710678);
    lp2_.setLowpass(sr_, kWidthCrossoverHz, 0.70710678);
    hp1_.setHighpass(sr_, kWidthCrossoverHz, 0.70710678);
    hp2_.setHighpass(sr_, kWidthCrossoverHz, 0.70710678);

    // Niemitalo 90-degree quadrature allpass coefficients (from SublabModule).
    // a_m chain on low:
    apWidthLow_[0].a = 0.1617584983677;
    apWidthLow_[1].a = 0.7330289323414;
    apWidthLow_[2].a = 0.9453497003291;
    apWidthLow_[3].a = 0.9905991566845;
    // a_m chain on high:
    apWidthM_[0].a = 0.1617584983677;
    apWidthM_[1].a = 0.7330289323414;
    apWidthM_[2].a = 0.9453497003291;
    apWidthM_[3].a = 0.9905991566845;
    // a_s chain on high:
    apWidthS_[0].a = 0.4794008655888;
    apWidthS_[1].a = 0.8762184935393;
    apWidthS_[2].a = 0.9765975895081;
    apWidthS_[3].a = 0.9974992559355;

    sHiDelay_ = 0.0;
    widthSmooth_ = 0.0;
    widthInit_ = false;
}

void StereoWidener::process(float* inL, float* inR, float* outL, float* outR, int frames, double width) {
    if (!inL || !inR || !outL || !outR || frames <= 0) return;

    // Smooth width for zipper-free changes.
    const double widthSmoothCoeff = 1.0 - std::exp(-1.0 / (sr_ * 0.010));  // 10 ms smoothing
    widthSmooth_ += (width - widthSmooth_) * widthSmoothCoeff;
    double w = std::clamp(widthSmooth_, 0.0, 1.0);

    // Snap width on first call so WIDTH=0 is immediately bit-identical mono.
    if (!widthInit_) {
        widthSmooth_ = w;
        widthInit_ = true;
    }

    if (w <= 0.0) {
        for (int i = 0; i < frames; ++i) {
            outL[i] = inL[i];
            outR[i] = inR[i];
        }
        return;
    }

    for (int i = 0; i < frames; ++i) {
        double l = inL[i];
        double r = inR[i];

        // Mono sum and original stereo difference.
        const double mono = 0.5 * (l + r);
        const double origSide = 0.5 * (l - r);

        // LR4 crossover at 220 Hz.
        const double low = lp2_.process(lp1_.process(mono));
        const double high = hp2_.process(hp1_.process(mono));

        // Apply 90-degree quadrature to high band.
        const double mHi = apWidthM_[0].process(apWidthM_[1].process(apWidthM_[2].process(apWidthM_[3].process(high))));
        const double sIn = sHiDelay_;
        sHiDelay_ = high;
        const double sHi = apWidthS_[0].process(apWidthS_[1].process(apWidthS_[2].process(apWidthS_[3].process(sIn))));
        // Apply 90-degree quadrature to low band too (aligned to mHi chain).
        const double lowI = apWidthLow_[0].process(apWidthLow_[1].process(apWidthLow_[2].process(apWidthLow_[3].process(low))));

        // Width-applied stereo output:
        // L = mid + side, R = mid - side
        // mid = low + mHi (phase-aligned mono core)
        // side = origSide * (1.0 + 0.5 * w) + sHi * w
        const double wEff = w * 0.65;
        double outLf = low + mHi + origSide * (1.0 + 0.5 * w) + sHi * wEff;
        double outRf = low + mHi - origSide * (1.0 + 0.5 * w) - sHi * wEff;

        // Normalize to prevent energy buildup at width == 1.0.
        const double norm = 1.0 / std::sqrt(1.0 + wEff * wEff);
        outLf *= norm;
        outRf *= norm;

        outL[i] = static_cast<float>(outLf);
        outR[i] = static_cast<float>(outRf);
    }
}

}  // namespace expander
