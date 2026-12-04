#include "Reverb.h"

#include <algorithm>

namespace expander {

namespace {
constexpr double kTuningL[4] = {1116.0, 1188.0, 1277.0, 1356.0};
constexpr double kTuningR[4] = {1139.0, 1211.0, 1300.0, 1379.0};
constexpr int kStereoSpread = 23;
constexpr double kApTuning[2] = {556.0, 441.0};
}  // namespace

double Reverb::Comb::process(double x) {
    const double out = buf[static_cast<size_t>(pos)];
    store = out * (1.0 - damp) + store * damp;
    buf[static_cast<size_t>(pos)] = static_cast<float>(x + store * feedback);
    pos = (pos + 1) % static_cast<int>(buf.size());
    return out;
}

double Reverb::Allpass::process(double x) {
    const double bufout = buf[static_cast<size_t>(pos)];
    const double out = -x + bufout;
    buf[static_cast<size_t>(pos)] = static_cast<float>(x + bufout * feedback);
    pos = (pos + 1) % static_cast<int>(buf.size());
    return out;
}

Reverb::Reverb() = default;

void Reverb::prepare(double sampleRate) {
    sr_ = sampleRate;
    auto init = [&](std::array<Comb, 4>& c, const double* tun) {
        for (int i = 0; i < 4; ++i) {
            const int n = static_cast<int>((tun[i] + (i == 3 ? kStereoSpread : 0.0)) * sr_ / 44100.0);
            c[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::max(1, n)), 0.0f);
            c[static_cast<size_t>(i)].pos = 0;
            c[static_cast<size_t>(i)].store = 0.0;
        }
    };
    init(combL_, kTuningL);
    init(combR_, kTuningR);
    for (int i = 0; i < 2; ++i) {
        const int n = static_cast<int>((kApTuning[static_cast<size_t>(i)] + (i == 1 ? kStereoSpread : 0.0)) * sr_ / 44100.0);
        apL_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::max(1, n)), 0.0f);
        apR_[static_cast<size_t>(i)].buf.assign(static_cast<size_t>(std::max(1, n)), 0.0f);
        apL_[static_cast<size_t>(i)].pos = 0;
        apR_[static_cast<size_t>(i)].pos = 0;
    }
    setSize(size_);
    setDecay(decay_);
    setDamping(damping_);
}

void Reverb::setSize(double size) {
    size_ = std::clamp(size, 0.0, 1.0);
    const double scale = 0.5 + size_ * 1.5;
    for (int i = 0; i < 4; ++i) {
        combL_[static_cast<size_t>(i)].feedback = std::clamp(decay_ * scale, 0.0, 0.98);
        combR_[static_cast<size_t>(i)].feedback = std::clamp(decay_ * scale, 0.0, 0.98);
    }
}

void Reverb::setDecay(double decay) {
    decay_ = std::clamp(decay, 0.0, 1.0);
    setSize(size_);
}

void Reverb::setDamping(double damping) {
    damping_ = std::clamp(damping, 0.0, 1.0);
    const double d = damping_ * 0.4;
    for (int i = 0; i < 4; ++i) {
        combL_[static_cast<size_t>(i)].damp = d;
        combR_[static_cast<size_t>(i)].damp = d;
        combL_[static_cast<size_t>(i)].damp1 = d;
        combR_[static_cast<size_t>(i)].damp1 = d;
    }
}

void Reverb::setMix(double mix) { mix_ = std::clamp(mix, 0.0, 1.0); }

void Reverb::reset() {
    for (auto& c : combL_) { std::fill(c.buf.begin(), c.buf.end(), 0.0f); c.pos = 0; c.store = 0.0; }
    for (auto& c : combR_) { std::fill(c.buf.begin(), c.buf.end(), 0.0f); c.pos = 0; c.store = 0.0; }
    for (auto& a : apL_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
    for (auto& a : apR_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
}

void Reverb::process(float* L, float* R, int frames) {
    for (int i = 0; i < frames; ++i) {
        const double inL = L[i];
        const double inR = R[i];
        double outL = 0.0;
        double outR = 0.0;
        for (int j = 0; j < 4; ++j) {
            outL += combL_[static_cast<size_t>(j)].process(inL);
            outR += combR_[static_cast<size_t>(j)].process(inR);
        }
        for (int j = 0; j < 2; ++j) {
            outL = apL_[static_cast<size_t>(j)].process(outL);
            outR = apR_[static_cast<size_t>(j)].process(outR);
        }
        L[i] = static_cast<float>(inL * (1.0 - mix_) + outL * mix_ * 0.25);
        R[i] = static_cast<float>(inR * (1.0 - mix_) + outR * mix_ * 0.25);
    }
}

}  // namespace expander