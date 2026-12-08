#include "Delay.h"

#include <algorithm>
#include <cmath>

namespace expander {

Delay::Delay() = default;

void Delay::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    const double maxSeconds = 4.0;
    const int n = static_cast<int>(maxSeconds * sr_) + maxBlock + 1;
    bufL_.assign(static_cast<size_t>(n), 0.0f);
    bufR_.assign(static_cast<size_t>(n), 0.0f);
    write_ = 0;
    dampL_ = 0.0;
    dampR_ = 0.0;
    delayInit_ = false;
    delaySmooth_ = (60.0 / bpm_) * sr_ * division_;
}

void Delay::setTempo(double bpm) { bpm_ = std::clamp(bpm, 20.0, 400.0); }
void Delay::setDivision(double division) { division_ = std::clamp(division, 0.03125, 2.0); }
void Delay::setFeedback(double f) { feedback_ = std::clamp(f, 0.0, 0.95); }
void Delay::setDamping(double d) { damping_ = std::clamp(d, 0.0, 1.0); }
void Delay::setMix(double m) { mix_ = std::clamp(m, 0.0, 1.0); }
void Delay::setPingPong(bool p) { pingPong_ = p; }

void Delay::reset() {
    std::fill(bufL_.begin(), bufL_.end(), 0.0f);
    std::fill(bufR_.begin(), bufR_.end(), 0.0f);
    write_ = 0;
    dampL_ = 0.0;
    dampR_ = 0.0;
    delayInit_ = false;
    delaySmooth_ = (60.0 / bpm_) * sr_ * division_;
}

void Delay::process(float* L, float* R, int frames) {
    const int n = static_cast<int>(bufL_.size());
    const double targetDelay = std::clamp((60.0 / bpm_) * sr_ * division_, 1.0, static_cast<double>(n - 2));
    if (!delayInit_) { delaySmooth_ = targetDelay; delayInit_ = true; }
    const double coeff = 1.0 - std::exp(-1.0 / (0.06 * sr_));
    const double fb = feedback_;
    const double damp = 1.0 - damping_ * 0.7;

    for (int i = 0; i < frames; ++i) {
        delaySmooth_ += (targetDelay - delaySmooth_) * coeff;
        double rp = static_cast<double>(write_) - delaySmooth_;
        while (rp < 0.0) rp += static_cast<double>(n);
        while (rp >= static_cast<double>(n)) rp -= static_cast<double>(n);
        const int i0 = static_cast<int>(rp) % n;
        const int i1 = (i0 + 1) % n;
        const double frac = rp - std::floor(rp);
        double dl = bufL_[static_cast<size_t>(i0)] * (1.0 - frac) + bufL_[static_cast<size_t>(i1)] * frac;
        double dr = bufR_[static_cast<size_t>(i0)] * (1.0 - frac) + bufR_[static_cast<size_t>(i1)] * frac;

        dampL_ = dl * damp + dampL_ * (1.0 - damp);
        dampR_ = dr * damp + dampR_ * (1.0 - damp);

        if (pingPong_) {
            const double inMono = 0.5 * (L[i] + R[i]);
            bufL_[static_cast<size_t>(write_)] = static_cast<float>(inMono + dampR_ * fb);
            bufR_[static_cast<size_t>(write_)] = static_cast<float>(dampL_ * fb);
        } else {
            bufL_[static_cast<size_t>(write_)] = static_cast<float>(L[i] + dampL_ * fb);
            bufR_[static_cast<size_t>(write_)] = static_cast<float>(R[i] + dampR_ * fb);
        }

        L[i] = static_cast<float>(L[i] * (1.0 - mix_) + dl * mix_);
        R[i] = static_cast<float>(R[i] * (1.0 - mix_) + dr * mix_);

        write_ = (write_ + 1) % n;
    }
}

}  // namespace expander