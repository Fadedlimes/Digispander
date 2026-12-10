#pragma once

#include <algorithm>
#include <cmath>

namespace expander {

// CZ phase-distortion preview sample for waveform `type` (0..7: SAW, SQR,
// PULSE, DBL-SIN, HLF-SIN, RES-SAW, RES-TRI, RES-TRP) at phase `t` (0..2 for
// the 2-cycle preview), scaled by DCW `amount` (0..1). Mirrors PdModule's
// czSample(); at amount == 0 every type is a pure -cos(2*pi*t) sine.
// Used by drawPdCurve and unit tests.
inline double pdCurveSample(int type, double t, double amount) {
    const double p = t - std::floor(t);
    const double d = std::clamp(amount, 0.0, 1.0);
    const double P = 6.283185307179586;
    switch (type) {
        case 1: {  // SQR
            const double wp = p + d * (std::min(2.0 * p, 0.5) + 2.0 * std::max(p - 0.75, 0.0) - p);
            return -std::cos(P * wp);
        }
        case 2: {  // PULSE
            const double pw = 0.1 + d * 0.8;
            const double q = (p < pw) ? (p / pw) * 0.5 : 0.5 + (p - pw) * (0.5 / (1.0 - pw));
            return -std::cos(P * (p + d * (q - p)));
        }
        case 3:  // DBL-SIN
            return -std::cos(P * p * (1.0 + d));
        case 4: {  // HLF-SIN
            const double q = (p < 0.5) ? 2.0 * p : 0.0;
            double s = -std::cos(P * (p + d * (q - p)));
            if (p >= 0.5) s *= (1.0 - d);
            return s;
        }
        case 5:
        case 6:
        case 7: {  // RES-SAW / RES-TRI / RES-TRP
            const double car = -std::cos(P * p * (1.0 + 11.0 * d));
            double winRaw;
            if (type == 5) winRaw = 1.0 - p;
            else if (type == 6) winRaw = 1.0 - std::fabs(2.0 * p - 1.0);
            else winRaw = std::clamp(std::min(p / 0.25, (1.0 - p) / 0.25), 0.0, 1.0);
            return car * ((1.0 - d) + d * winRaw);
        }
        default: {  // SAW (type 0)
            const double wp = p + d * (std::min(2.0 * p, 0.5) + 0.6666667 * std::max(p - 0.25, 0.0) - p);
            return -std::cos(P * wp);
        }
    }
}

}  // namespace expander
