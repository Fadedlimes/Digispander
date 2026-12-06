#include "Compressor.h"

#include <algorithm>
#include <cmath>

namespace expander {

void Compressor::prepare(double sampleRate) {
    sr_ = sampleRate;
    // Recompute the detector highpass coefficient for the current rate.
    const double a = (scHpfHz_ > 1.0) ? std::exp(-6.283185307179586 * scHpfHz_ / sr_) : 0.0;
    scHpR_ = a;
}

void Compressor::setThreshold(double db) { threshold_ = std::clamp(db, -60.0, 0.0); }
void Compressor::setRatio(double ratio) { ratio_ = std::clamp(ratio, 1.0, 20.0); }
void Compressor::setAttack(double ms) { attack_ = std::clamp(ms, 0.1, 500.0); }
void Compressor::setRelease(double ms) { release_ = std::clamp(ms, 1.0, 2000.0); }
void Compressor::setMakeup(double db) { makeup_ = std::clamp(db, 0.0, 24.0); }
void Compressor::setMix(double mix) { mix_ = std::clamp(mix, 0.0, 1.0); }

void Compressor::setScHpf(double hz) {
    scHpfHz_ = std::clamp(hz, 0.0, 2000.0);
    scHpR_ = (scHpfHz_ > 1.0) ? std::exp(-6.283185307179586 * scHpfHz_ / sr_) : 0.0;
}

void Compressor::reset() {
    env_ = 0.0;
    scHpX1_ = 0.0;
    scHpY1_ = 0.0;
}

void Compressor::process(float* L, float* R, int frames) {
    processSidechain(L, R, nullptr, frames);
}

void Compressor::processSidechain(float* L, float* R, const float* sc, int frames) {
    const double atkCoef = std::exp(-1.0 / (0.001 * attack_ * sr_));
    const double relCoef = std::exp(-1.0 / (0.001 * release_ * sr_));
    const double makeup = std::pow(10.0, makeup_ / 20.0);
    const double thresh = std::pow(10.0, threshold_ / 20.0);
    const double slope = 1.0 - 1.0 / ratio_;
    const bool useHpf = scHpfHz_ > 1.0;
    float gr = 0.0f;

    for (int i = 0; i < frames; ++i) {
        const double l = L[i];
        const double r = R[i];
        double det;
        if (sc != nullptr) {
            // Mono sidechain detector with optional one-pole highpass.
            double x = sc[i];
            if (useHpf) {
                const double hp = scHpR_ * (scHpY1_ + x - scHpX1_);
                scHpX1_ = x;
                scHpY1_ = hp;
                x = hp;
            }
            det = std::fabs(x);
        } else {
            det = std::max(std::fabs(l), std::fabs(r));
        }
        const double coef = det > env_ ? atkCoef : relCoef;
        env_ = coef * env_ + (1.0 - coef) * det;

        double gain = 1.0;
        if (env_ > thresh) {
            gain = std::pow(env_ / thresh, -slope);
        }
        gr = std::max(gr, static_cast<float>((1.0 - gain) * 100.0));
        // Non-muting safety floor: max ~-28 dB attenuation even at extremes.
        const double target = std::max(gain * makeup, 0.04);
        const double outL = l * target;
        const double outR = r * target;
        L[i] = static_cast<float>(l * (1.0 - mix_) + outL * mix_);
        R[i] = static_cast<float>(r * (1.0 - mix_) + outR * mix_);
    }
    gr_ = gr;
}

}  // namespace expander