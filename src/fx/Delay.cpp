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
}

void Delay::process(float* L, float* R, int frames) {
    const double beatSamples = (60.0 / bpm_) * sr_;
    int delay = static_cast<int>(beatSamples * division_);
    const int n = static_cast<int>(bufL_.size());
    delay = std::clamp(delay, 1, n - frames - 1);
    const double fb = feedback_;
    const double damp = 1.0 - damping_ * 0.7;

    for (int i = 0; i < frames; ++i) {
        const int rp = (write_ - delay + n) % n;
        double dl = bufL_[static_cast<size_t>(rp)];
        double dr = bufR_[static_cast<size_t>(rp)];

        dampL_ = dl * damp + dampL_ * (1.0 - damp);
        dampR_ = dr * damp + dampR_ * (1.0 - damp);

        if (pingPong_) {
            bufL_[static_cast<size_t>(write_)] = static_cast<float>(L[i] + dampR_ * fb);
            bufR_[static_cast<size_t>(write_)] = static_cast<float>(R[i] + dampL_ * fb);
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