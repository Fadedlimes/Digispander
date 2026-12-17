#include "Delay.h"

#include <algorithm>
#include <cmath>

namespace expander {

namespace {
constexpr double kPi = 3.14159265358979323846;

// Soft asymmetric saturation for the tape feedback loop: the quadratic term
// rounds positive and negative peaks differently (even-order warmth), the
// tanh bounds the loop so repeats can never run away.
double tapeSat(double v) {
    return std::tanh(1.25 * v + 0.18 * v * std::fabs(v)) * 0.78;
}

// Gentle BBD compander grit: soft-clip the feedback signal (compress loud
// repeats down, keep quiet ones near-unity with mild grit). Small-signal
// slope is 1.8 * 0.5 = 0.9 < 1, so the feedback loop always decays.
double bbdGrit(double v) {
    return std::tanh(1.8 * v) * 0.5;
}
}  // namespace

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
    tapeHpL_ = tapeHpR_ = 0.0;
    tapeLpL_ = tapeLpR_ = 0.0;
    bbdLp2L_ = bbdLp2R_ = 0.0;
    wowPhase_ = 0.0;
    flutterPhase_ = 0.0;
    delayInit_ = false;
    delaySmooth_ = (60.0 / bpm_) * sr_ * division_;
}

void Delay::setTempo(double bpm) { bpm_ = std::clamp(bpm, 20.0, 400.0); }
void Delay::setDivision(double division) { division_ = std::clamp(division, 0.03125, 2.0); }
void Delay::setFeedback(double f) { feedback_ = std::clamp(f, 0.0, 0.95); }
void Delay::setDamping(double d) { damping_ = std::clamp(d, 0.0, 1.0); }
void Delay::setMix(double m) { mix_ = std::clamp(m, 0.0, 1.0); }
void Delay::setPingPong(bool p) { pingPong_ = p; }

void Delay::setType(int type) {
    const int t = std::clamp(type, 0, 2);
    if (t == type_) return;
    type_ = t;
    // Drop the colouring-loop states of the previous type (buffers and the
    // shared damping states are kept): no allocation, click-free enough for
    // a UI-driven switch and states re-converge within a few samples.
    tapeHpL_ = tapeHpR_ = 0.0;
    tapeLpL_ = tapeLpR_ = 0.0;
    bbdLp2L_ = bbdLp2R_ = 0.0;
}

void Delay::setWetOnly(bool wetOnly) {
    wetOnly_ = wetOnly;
}

void Delay::reset() {
    std::fill(bufL_.begin(), bufL_.end(), 0.0f);
    std::fill(bufR_.begin(), bufR_.end(), 0.0f);
    write_ = 0;
    dampL_ = 0.0;
    dampR_ = 0.0;
    tapeHpL_ = tapeHpR_ = 0.0;
    tapeLpL_ = tapeLpR_ = 0.0;
    bbdLp2L_ = bbdLp2R_ = 0.0;
    wowPhase_ = 0.0;
    flutterPhase_ = 0.0;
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
    // Type-specific feedback-loop coefficients (computed once per block).
    const double tapeHpA = 1.0 - std::exp(-2.0 * kPi * 75.0 / sr_);
    const double tapeLpA = 1.0 - std::exp(-2.0 * kPi * (3000.0 * (1.0 - damping_ * 0.45)) / sr_);
    const double bbdLp2A = std::clamp(1.0 - damping_ * 0.85, 0.05, 1.0);
    const double bbdClockOffset = sr_ * 0.0008;  // ~0.8 ms R clock offset (BBD)

    auto readCh = [&](const std::vector<float>& buf, double len) {
        double rp = static_cast<double>(write_) - len;
        while (rp < 0.0) rp += static_cast<double>(n);
        while (rp >= static_cast<double>(n)) rp -= static_cast<double>(n);
        const int i0 = static_cast<int>(rp) % n;
        const int i1 = (i0 + 1) % n;
        const double frac = rp - std::floor(rp);
        return buf[static_cast<size_t>(i0)] * (1.0 - frac) + buf[static_cast<size_t>(i1)] * frac;
    };

    for (int i = 0; i < frames; ++i) {
        delaySmooth_ += (targetDelay - delaySmooth_) * coeff;

        // Effective read lengths: Clean uses delaySmooth_ for both channels
        // (bit-identical to the original algorithm). Tape adds wow+flutter
        // modulation; BBD offsets the R bucket clock slightly.
        double lenL = delaySmooth_;
        double lenR = delaySmooth_;
        if (type_ == 1) {
            wowPhase_ += 2.0 * kPi * 0.55 / sr_;
            flutterPhase_ += 2.0 * kPi * 5.2 / sr_;
            const double mod = delaySmooth_ * (0.0035 * std::sin(wowPhase_) + 0.0012 * std::sin(flutterPhase_));
            lenL = lenR = std::max(1.0, delaySmooth_ + mod);
        } else if (type_ == 2) {
            lenR = delaySmooth_ + bbdClockOffset;
        }

        const double dl = readCh(bufL_, lenL);
        const double dr = readCh(bufR_, lenR);

        dampL_ = dl * damp + dampL_ * (1.0 - damp);
        dampR_ = dr * damp + dampR_ * (1.0 - damp);

        // Feedback signals: Clean is exactly the shared damping poles.
        double fbL = dampL_;
        double fbR = dampR_;
        if (type_ == 1) {
            // Tape loop: ~75 Hz HP (kills sub buildup) -> extra dark LP ->
            // soft asymmetric saturation. Repeats age organically.
            tapeHpL_ += tapeHpA * (dampL_ - tapeHpL_);
            tapeHpR_ += tapeHpA * (dampR_ - tapeHpR_);
            tapeLpL_ += tapeLpA * ((dampL_ - tapeHpL_) - tapeLpL_);
            tapeLpR_ += tapeLpA * ((dampR_ - tapeHpR_) - tapeLpR_);
            fbL = tapeSat(tapeLpL_);
            fbR = tapeSat(tapeLpR_);
        } else if (type_ == 2) {
            // BBD loop: second cascaded pole (steeper rolloff, scaled by
            // damping) + gentle soft-clip compander grit.
            bbdLp2L_ += bbdLp2A * (dampL_ - bbdLp2L_);
            bbdLp2R_ += bbdLp2A * (dampR_ - bbdLp2R_);
            fbL = bbdGrit(bbdLp2L_);
            fbR = bbdGrit(bbdLp2R_);
        }

        if (pingPong_) {
            const double inMono = 0.5 * (L[i] + R[i]);
            bufL_[static_cast<size_t>(write_)] = static_cast<float>(inMono + fbR * fb);
            bufR_[static_cast<size_t>(write_)] = static_cast<float>(fbL * fb);
        } else {
            bufL_[static_cast<size_t>(write_)] = static_cast<float>(L[i] + fbL * fb);
            bufR_[static_cast<size_t>(write_)] = static_cast<float>(R[i] + fbR * fb);
        }

        if (wetOnly_) {
            // Send-return mode: output PURE wet signal scaled by mix_
            L[i] = static_cast<float>(dl * mix_);
            R[i] = static_cast<float>(dr * mix_);
        } else {
            // Insert mode: dry + wet mix
            L[i] = static_cast<float>(L[i] * (1.0 - mix_) + dl * mix_);
            R[i] = static_cast<float>(R[i] * (1.0 - mix_) + dr * mix_);
        }

        write_ = (write_ + 1) % n;
    }
}

}  // namespace expander
