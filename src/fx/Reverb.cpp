#include "Reverb.h"

#include <algorithm>
#include <cmath>

namespace expander {

namespace {
constexpr double kTuningL[4] = {1116.0, 1188.0, 1277.0, 1356.0};
constexpr double kTuningR[4] = {1139.0, 1211.0, 1300.0, 1379.0};
constexpr int kStereoSpread = 23;
constexpr double kApTuning[2] = {556.0, 441.0};
// Spring dispersive cascade tunings (@44.1 kHz samples) and tank lengths.
constexpr double kSpringApTuning[7] = {131.0, 149.0, 167.0, 181.0, 197.0, 211.0, 227.0};
constexpr double kSpringTankSecMin = 0.028;  // at size=0
constexpr double kSpringTankSecMax = 0.046;  // at size=1
// Plate diffuser / figure-8 allpass tunings (@44.1 kHz samples).
constexpr double kPlateDiffTuning[4] = {142.0, 170.0, 199.0, 231.0};
constexpr double kPlateApTuning[2] = {341.0, 405.0};
constexpr double kPlateTankSecMin = 0.028;   // at size=0
constexpr double kPlateTankSecMax = 0.063;   // at size=1

constexpr double kPi = 3.14159265358979323846;

// Fractional-delay read: sample `len` samples behind `write` (circular).
double readFrac(const std::vector<float>& buf, int write, double len) {
    const int n = static_cast<int>(buf.size());
    if (n <= 0) return 0.0;
    double rp = static_cast<double>(write) - len;
    while (rp < 0.0) rp += static_cast<double>(n);
    while (rp >= static_cast<double>(n)) rp -= static_cast<double>(n);
    const int i0 = static_cast<int>(rp) % n;
    const int i1 = (i0 + 1) % n;
    const double frac = rp - std::floor(rp);
    return buf[static_cast<size_t>(i0)] * (1.0 - frac) + buf[static_cast<size_t>(i1)] * frac;
}

double onePoleCoeff(double sr, double fcHz) {
    const double a = 1.0 - std::exp(-2.0 * kPi * std::max(10.0, fcHz) / sr);
    return std::clamp(a, 0.0, 1.0);
}

int scaledLen(double sr, double samplesAt44100) {
    return std::max(1, static_cast<int>(samplesAt44100 * sr / 44100.0));
}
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
    // Spring: cascade + tanks sized for size=1 (max length) up front, so
    // setType()/setSize() on the audio thread never allocate.
    for (int i = 0; i < 7; ++i) {
        auto& ap = springAp_[static_cast<size_t>(i)];
        ap.buf.assign(static_cast<size_t>(scaledLen(sr_, kSpringApTuning[i])), 0.0f);
        ap.pos = 0;
        ap.feedback = 0.55;
    }
    {
        const int n = static_cast<int>(kSpringTankSecMax * sr_) + 2048;
        springTankL_.assign(static_cast<size_t>(n), 0.0f);
        springTankR_.assign(static_cast<size_t>(n), 0.0f);
    }
    // Plate: diffusers + figure-8 allpasses + tanks at max (size=1) length.
    for (int i = 0; i < 4; ++i) {
        auto& ap = plateDiff_[static_cast<size_t>(i)];
        ap.buf.assign(static_cast<size_t>(scaledLen(sr_, kPlateDiffTuning[i])), 0.0f);
        ap.pos = 0;
        ap.feedback = 0.62;
    }
    for (int i = 0; i < 2; ++i) {
        auto& l = plateApL_[static_cast<size_t>(i)];
        auto& r = plateApR_[static_cast<size_t>(i)];
        l.buf.assign(static_cast<size_t>(scaledLen(sr_, kPlateApTuning[i])), 0.0f);
        r.buf.assign(static_cast<size_t>(scaledLen(sr_, kPlateApTuning[i] + 17.0)), 0.0f);
        l.pos = 0;
        r.pos = 0;
        l.feedback = 0.5;
        r.feedback = 0.5;
    }
    {
        const int n = static_cast<int>(kPlateTankSecMax * sr_) + 2048;
        plateTankL_.assign(static_cast<size_t>(n), 0.0f);
        plateTankR_.assign(static_cast<size_t>(n), 0.0f);
    }
    clearAllStates();
    setSize(size_);
    setDecay(decay_);
    setDamping(damping_);
}

void Reverb::setType(int type) {
    const int t = std::clamp(type, 0, 2);
    if (t == type_) return;
    type_ = t;
    // Switching algorithms mid-stream: zero every buffer/state so no stale
    // energy from the previous mode rings on (no allocation, no clicks
    // beyond the intentional tail cut).
    clearAllStates();
}

void Reverb::setSize(double size) {
    size_ = std::clamp(size, 0.0, 1.0);
    const double scale = 0.5 + size_ * 1.5;
    for (int i = 0; i < 4; ++i) {
        combL_[static_cast<size_t>(i)].feedback = std::clamp(decay_ * scale, 0.0, 0.85);
        combR_[static_cast<size_t>(i)].feedback = std::clamp(decay_ * scale, 0.0, 0.85);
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

void Reverb::setWetOnly(bool wetOnly) {
    wetOnly_ = wetOnly;
}

void Reverb::clearAllStates() {
    for (auto& c : combL_) { std::fill(c.buf.begin(), c.buf.end(), 0.0f); c.pos = 0; c.store = 0.0; }
    for (auto& c : combR_) { std::fill(c.buf.begin(), c.buf.end(), 0.0f); c.pos = 0; c.store = 0.0; }
    for (auto& a : apL_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
    for (auto& a : apR_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
    for (auto& a : springAp_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
    for (auto& a : plateDiff_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
    for (auto& a : plateApL_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
    for (auto& a : plateApR_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
    std::fill(springTankL_.begin(), springTankL_.end(), 0.0f);
    std::fill(springTankR_.begin(), springTankR_.end(), 0.0f);
    std::fill(plateTankL_.begin(), plateTankL_.end(), 0.0f);
    std::fill(plateTankR_.begin(), plateTankR_.end(), 0.0f);
    springWrite_ = 0;
    plateWrite_ = 0;
    springHpState_ = 0.0;
    springLpState_ = 0.0;
    springTankLpL_ = 0.0;
    springTankLpR_ = 0.0;
    springPhase_ = 0.0;
    plateLpL_ = 0.0;
    plateLpR_ = 0.0;
    platePhase_ = 0.0;
}

void Reverb::reset() { clearAllStates(); }

void Reverb::processHall(float* L, float* R, int frames) {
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
        if (wetOnly_) {
            // Send-return mode: PURE wet, soft-limited so high mixes bloom
            // instead of digitally clipping the return bus. Gain scaled to
            // match Plate loudness (Hall's 4-comb raw sum runs ~4x hotter;
            // tanh bounds the return so it never hard-clips).
            L[i] = static_cast<float>(std::tanh(outL * mix_ * 0.15));
            R[i] = static_cast<float>(std::tanh(outR * mix_ * 0.15));
        } else {
            L[i] = static_cast<float>(inL * (1.0 - mix_) + outL * mix_ * 0.15);
            R[i] = static_cast<float>(inR * (1.0 - mix_) + outR * mix_ * 0.15);
        }
    }
}

void Reverb::processSpring(float* L, float* R, int frames) {
    if (springTankL_.empty() || springAp_[0].buf.empty()) return;
    const double sr = sr_;
    const double tankSec = kSpringTankSecMin + (kSpringTankSecMax - kSpringTankSecMin) * size_;
    const double lenLBase = tankSec * sr;
    const double lenRBase = lenLBase * 1.007 + 17.0;
    // Feedback strictly < 1 at every size/decay (max 0.85) -> always decays.
    const double fb = std::clamp(decay_ * (0.5 + 0.35 * size_), 0.0, 0.85);
    const double hpA = onePoleCoeff(sr, 180.0);
    const double inLpA = onePoleCoeff(sr, 5500.0 * (1.0 - 0.6 * damping_));
    const double tankLpA = onePoleCoeff(sr, 3500.0 * (1.0 - 0.75 * damping_) + 300.0);
    const double modDepth = 0.0004 * sr;  // +/-0.4 ms tank wobble
    const int tankN = static_cast<int>(springTankL_.size());

    for (int i = 0; i < frames; ++i) {
        const double in = 0.5 * (static_cast<double>(L[i]) + static_cast<double>(R[i]));
        // Input band-pass (~180 Hz HP .. ~5500 Hz LP): thins the excitation
        // and is the "damping" tone control for the tank drive.
        springHpState_ += hpA * (in - springHpState_);
        const double bp = in - springHpState_;
        springLpState_ += inLpA * (bp - springLpState_);
        // Dispersive all-pass cascade: each stage smears transients in time
        // (the spring "boing"/chirp dispersion) before the tank.
        double x = springLpState_;
        for (auto& ap : springAp_) x = ap.process(x);

        springPhase_ += 2.0 * kPi * 0.31 / sr;
        const double mod = std::sin(springPhase_) * modDepth;
        const double readL = readFrac(springTankL_, springWrite_, lenLBase + mod);
        const double readR = readFrac(springTankR_, springWrite_, lenRBase - mod);

        // Damped same-side feedback + gentle tanh tank saturation.
        springTankLpL_ += tankLpA * (readL - springTankLpL_);
        springTankLpR_ += tankLpA * (readR - springTankLpR_);
        const double writeL = std::tanh(x + springTankLpL_ * fb);
        const double writeR = std::tanh(x + springTankLpR_ * fb);
        springTankL_[static_cast<size_t>(springWrite_)] = static_cast<float>(writeL);
        springTankR_[static_cast<size_t>(springWrite_)] = static_cast<float>(writeR);
        springWrite_ = (springWrite_ + 1) % tankN;

        if (wetOnly_) {
            // Send-return mode: PURE wet, soft-limited so high mixes bloom
            // instead of digitally clipping the return bus.
            L[i] = static_cast<float>(std::tanh(readL * mix_ * 0.60));
            R[i] = static_cast<float>(std::tanh(readR * mix_ * 0.60));
        } else {
            L[i] = static_cast<float>(L[i] * (1.0 - mix_) + readL * mix_ * 0.6);
            R[i] = static_cast<float>(R[i] * (1.0 - mix_) + readR * mix_ * 0.6);
        }
    }
}

void Reverb::processPlate(float* L, float* R, int frames) {
    if (plateTankL_.empty() || plateDiff_[0].buf.empty()) return;
    const double sr = sr_;
    const double tankSec = kPlateTankSecMin + (kPlateTankSecMax - kPlateTankSecMin) * size_;
    const double lenLBase = tankSec * sr;
    const double lenRBase = lenLBase * 1.011 + 29.0;
    // Feedback strictly < 1 at every size/decay (max 0.85) -> always decays.
    const double fb = std::clamp(decay_ * (0.45 + 0.4 * size_), 0.0, 0.85);
    const double dampA = onePoleCoeff(sr, 6500.0 * (1.0 - 0.8 * damping_) + 400.0);
    const double modDepth = 0.001 * sr;  // +/-1 ms tank modulation
    const int tankN = static_cast<int>(plateTankL_.size());

    for (int i = 0; i < frames; ++i) {
        const double in = 0.5 * (static_cast<double>(L[i]) + static_cast<double>(R[i]));
        // 4 input diffuser all-passes densify the attack.
        double x = in;
        for (auto& ap : plateDiff_) x = ap.process(x);

        platePhase_ += 2.0 * kPi * 0.27 / sr;
        const double mod = std::sin(platePhase_) * modDepth;
        const double readL = readFrac(plateTankL_, plateWrite_, lenLBase + mod);
        const double readR = readFrac(plateTankR_, plateWrite_, lenRBase - mod);

        // Cross-coupled damped feedback (L read feeds R write and vice
        // versa). The figure-8 all-pass pair sits on the wet OUTPUT tap
        // only (below), NOT in this loop: the Freeverb-style allpass has
        // up to (2+g)/(1+g) ~ 1.6x gain at Nyquist, which inside a
        // feedback loop would push the loop gain above 1 and run away
        // to saturation. Here the loop gain is fb * tanh-slope <= 0.85.
        plateLpL_ += dampA * (readR - plateLpL_);
        plateLpR_ += dampA * (readL - plateLpR_);

        const double writeL = std::tanh(x + plateLpL_ * fb) * 0.9;
        const double writeR = std::tanh(x + plateLpR_ * fb) * 0.9;
        plateTankL_[static_cast<size_t>(plateWrite_)] = static_cast<float>(writeL);
        plateTankR_[static_cast<size_t>(plateWrite_)] = static_cast<float>(writeR);
        plateWrite_ = (plateWrite_ + 1) % tankN;

        double apL = readL;
        for (auto& ap : plateApL_) apL = ap.process(apL);
        double apR = readR;
        for (auto& ap : plateApR_) apR = ap.process(apR);
        const double wetL = 0.5 * (readL + apL);
        const double wetR = 0.5 * (readR + apR);
        if (wetOnly_) {
            // Send-return mode: PURE wet, soft-limited so high mixes bloom
            // instead of digitally clipping the return bus.
            L[i] = static_cast<float>(std::tanh(wetL * mix_ * 0.55));
            R[i] = static_cast<float>(std::tanh(wetR * mix_ * 0.55));
        } else {
            L[i] = static_cast<float>(L[i] * (1.0 - mix_) + wetL * mix_ * 0.55);
            R[i] = static_cast<float>(R[i] * (1.0 - mix_) + wetR * mix_ * 0.55);
        }
    }
}

void Reverb::process(float* L, float* R, int frames) {
    switch (type_) {
        case 1: processSpring(L, R, frames); break;
        case 2: processPlate(L, R, frames); break;
        case 0:
        default: processHall(L, R, frames); break;
    }
}

}  // namespace expander
