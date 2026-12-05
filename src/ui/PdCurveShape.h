#pragma once

#include <algorithm>
#include <cmath>

namespace expander {

// CZ phase-distortion audio sample for curve `type` (0..5) at phase `t` (0..1),
// scaled by `amount` (0..1). Returns -1..+1. Used by drawPdCurve and unit tests.
inline double pdCurveSample(int type, double t, double amount) {
    const double p = t - std::floor(t);
    const double eff = std::max(0.7, std::clamp(amount, 0.0, 1.0));
    const double P = 6.283185307179586;
    double wp;
    switch (type) {
        case 0: wp = p + eff * (std::min(2.0 * p, 0.5) + 0.6666667 * std::max(p - 0.25, 0.0) - p); break;  // SAW
        case 1: wp = p + eff * (std::min(2.0 * p, 0.5) + 2.0 * std::max(p - 0.75, 0.0) - p); break;  // SQR
        case 2: { const double pw = 0.1 + eff * 0.8; wp = (p < pw) ? (p / pw) * 0.5 : 0.5; break; }    // PULSE
        case 3: wp = 2.0 * p; break;                                                                       // DBL
        case 4: wp = (p < 0.5) ? 2.0 * p : 0.0; break;                                                     // HALF
        default: wp = 4.0 * p; break;                                                                      // RES
    }
    double s = -std::cos(P * wp);
    if (type == 5) s *= std::exp(-t * 1.5);  // RES resonant decay
    return s;
}

}  // namespace expander