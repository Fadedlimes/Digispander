#pragma once

#include <algorithm>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace expander {

struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;

    void reset() {
        z1 = 0.0;
        z2 = 0.0;
    }

    // Clamp cutoff to a safely stable range for any topology.
    static double clampFreq(double sr, double freq) {
        return std::clamp(freq, 20.0, 0.42 * sr);
    }
    static double clampQ(double q) {
        return std::clamp(q, 0.5, 20.0);
    }

    void setLowShelf(double sr, double freq, double gainDb, double slope) {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * M_PI * freq / sr;
        const double c = std::cos(w);
        const double s = std::sin(w);
        const double alpha = s / 2.0 * std::sqrt((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
        const double sq = 2.0 * std::sqrt(A) * alpha;
        const double a0 = (A + 1.0) + (A - 1.0) * c + sq;
        b0 = A * ((A + 1.0) - (A - 1.0) * c + sq) / a0;
        b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * c) / a0;
        b2 = A * ((A + 1.0) - (A - 1.0) * c - sq) / a0;
        a1 = -2.0 * ((A - 1.0) + (A + 1.0) * c) / a0;
        a2 = ((A + 1.0) + (A - 1.0) * c - sq) / a0;
    }

    void setHighShelf(double sr, double freq, double gainDb, double slope) {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * M_PI * freq / sr;
        const double c = std::cos(w);
        const double s = std::sin(w);
        const double alpha = s / 2.0 * std::sqrt((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
        const double sq = 2.0 * std::sqrt(A) * alpha;
        const double a0 = (A + 1.0) - (A - 1.0) * c + sq;
        b0 = A * ((A + 1.0) + (A - 1.0) * c + sq) / a0;
        b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * c) / a0;
        b2 = A * ((A + 1.0) + (A - 1.0) * c - sq) / a0;
        a1 = 2.0 * ((A - 1.0) - (A + 1.0) * c) / a0;
        a2 = ((A + 1.0) - (A - 1.0) * c - sq) / a0;
    }

    void setPeaking(double sr, double freq, double gainDb, double q) {
        freq = clampFreq(sr, freq);
        q = clampQ(q);
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * M_PI * freq / sr;
        const double c = std::cos(w);
        const double s = std::sin(w);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha / A;
        b0 = (1.0 + alpha * A) / a0;
        b1 = (-2.0 * c) / a0;
        b2 = (1.0 - alpha * A) / a0;
        a1 = (-2.0 * c) / a0;
        a2 = (1.0 - alpha / A) / a0;
    }

    void setLowpass(double sr, double freq, double q) {
        freq = clampFreq(sr, freq);
        q = clampQ(q);
        const double w = 2.0 * M_PI * freq / sr;
        const double c = std::cos(w);
        const double s = std::sin(w);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = (1.0 - c) / 2.0 / a0;
        b1 = (1.0 - c) / a0;
        b2 = b0;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void setHighpass(double sr, double freq, double q) {
        freq = clampFreq(sr, freq);
        q = clampQ(q);
        const double w = 2.0 * M_PI * freq / sr;
        const double c = std::cos(w);
        const double s = std::sin(w);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = (1.0 + c) / 2.0 / a0;
        b1 = -(1.0 + c) / a0;
        b2 = b0;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - alpha) / a0;
    }

    // Standard RBJ bandpass: unity gain at center freq, -3dB at bandwidth = freq/q.
    void setBandpass(double sr, double freq, double q) {
        freq = clampFreq(sr, freq);
        q = clampQ(q);
        const double w = 2.0 * M_PI * freq / sr;
        const double c = std::cos(w);
        const double s = std::sin(w);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = s / 2.0 / a0;
        b1 = 0.0;
        b2 = -s / 2.0 / a0;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - alpha) / a0;
    }

    // Standard RBJ notch: unity gain except at center freq where gain -> 0.
    void setNotch(double sr, double freq, double q) {
        freq = clampFreq(sr, freq);
        q = clampQ(q);
        const double w = 2.0 * M_PI * freq / sr;
        const double c = std::cos(w);
        const double s = std::sin(w);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = 1.0 / a0;
        b1 = -2.0 * c / a0;
        b2 = 1.0 / a0;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - alpha) / a0;
    }

    // First-order allpass: H(z) = (g + z^-1) / (1 + g*z^-1), unity magnitude.
    void setAllpass(double g) {
        g = std::clamp(g, -0.999, 0.999);
        b0 = g;
        b1 = 1.0;
        b2 = 0.0;
        a1 = g;
        a2 = 0.0;
    }

    double process(double x) {
        // NaN/Inf guard: never let a non-finite state poison the bus.
        if (!std::isfinite(x)) {
            reset();
            return 0.0;
        }
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        if (!std::isfinite(y) || !std::isfinite(z1) || !std::isfinite(z2)) {
            reset();
            return 0.0;
        }
        return y;
    }
};

}  // namespace expander