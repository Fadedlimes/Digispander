#include "TrackInsert.h"

#include <algorithm>
#include <cmath>

namespace expander {

namespace {
constexpr double kPi = 3.14159265358979323846;

double quantize(double v, double step) {
    return std::clamp(std::round(v / step) * step, -1.0, 1.0);
}
}  // namespace

void TrackInsert::prepare(double sampleRate) {
    sr_ = sampleRate;
    reset();
}

void TrackInsert::setAmount(double amount) {
    amount_ = std::clamp(amount, 0.0, 1.0);
}

void TrackInsert::setType(int type) {
    type_ = std::clamp(type, 0, 2);
}

void TrackInsert::reset() {
    crushHoldL_ = 0.0;
    crushHoldR_ = 0.0;
    crushCounter_ = 0;
}

void TrackInsert::process(float* L, float* R, int frames) {
    if (!L || !R || frames <= 0) return;

    if (type_ == 1) {
        // CRUSH: amount == 0 is a transparent bypass.
        if (amount_ <= 0.0) return;
        // Hold length: 1 sample at amount->0 up to sr/1500 (~1.5 kHz) at 1.0,
        // exponential so the mid-range stays musical.
        const double ratio = std::max(1.0, sr_ / 1500.0);
        const int step = std::max(1, static_cast<int>(std::lround(std::pow(ratio, amount_))));
        // Bit depth: 16-bit down to 3-bit across the amount range.
        const int bits = static_cast<int>(std::clamp(std::lround(16.0 - amount_ * 13.0), 3L, 16L));
        const double qStep = 1.0 / static_cast<double>(1 << (bits - 1));
        const double makeup = 1.0 + 0.3 * amount_;  // decimation level compensation
        for (int i = 0; i < frames; ++i) {
            if (crushCounter_ <= 0) {
                // Silence deadzone: residuals below ~-80 dBFS quantize to
                // exact 0 instead of becoming constant background static
                // when idle or at low settings.
                crushHoldL_ = std::fabs(L[i]) < 1e-4 ? 0.0 : quantize(L[i], qStep);
                crushHoldR_ = std::fabs(R[i]) < 1e-4 ? 0.0 : quantize(R[i], qStep);
                crushCounter_ = step;
            }
            --crushCounter_;
            L[i] = static_cast<float>(crushHoldL_ * makeup);
            R[i] = static_cast<float>(crushHoldR_ * makeup);
        }
        return;
    }

    if (type_ == 2) {
        // FOLD: smooth West-Coast sine wavefolder. amount == 0 is a
        // transparent bypass; silent input stays exact 0 (sin(0) == 0).
        // The tanh ceiling (normalised by tanh(ceil) so full-scale peaks
        // land near unity) tames the fold peaks without hard clipping,
        // and the makeup term keeps the overall level balanced.
        if (amount_ <= 0.0) return;
        const double g = 1.0 + amount_ * 5.0;             // folder drive
        const double ceil = 1.0 + amount_ * 0.8;          // tanh ceiling drive
        const double ceilNorm = std::tanh(ceil);
        const double makeup = 1.15 / (1.0 + 0.8 * amount_);
        const double k = g * (kPi * 0.5);
        for (int i = 0; i < frames; ++i) {
            const double yL = std::sin(L[i] * k);
            const double yR = std::sin(R[i] * k);
            L[i] = static_cast<float>(std::tanh(yL * ceil) / ceilNorm * makeup);
            R[i] = static_cast<float>(std::tanh(yR * ceil) / ceilNorm * makeup);
        }
        return;
    }

    // SAT (0): original Drive tanh saturation; amount == 0 is bypass.
    if (amount_ <= 0.0) return;
    const double drive = 1.0 + amount_ * 8.0;
    const double norm = 1.0 / std::tanh(drive);
    for (int i = 0; i < frames; ++i) {
        L[i] = static_cast<float>(std::tanh(L[i] * drive) * norm);
        R[i] = static_cast<float>(std::tanh(R[i] * drive) * norm);
    }
}

}  // namespace expander
