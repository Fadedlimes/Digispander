#include "KickTomModule.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

namespace {
constexpr double kPi = 3.14159265358979323846;
inline float noise(uint32_t& rng) {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return static_cast<float>(rng & 0xFFFFFFu) / static_cast<float>(0x1000000u) * 2.0f - 1.0f;
}
}  // namespace

KickTomModule::KickTomModule() {
    static const char* const kModes[4] = {"606", "707", "808", "909"};
    static const char* const kVoices[3] = {"KICK", "LO TOM", "HI TOM"};
    specs_ = {{
        {"MODE",    16, 0.0, 3.0, 3.0, false, WidgetHint::Choice, kModes, 4},
        {"VOICE",   17, 0.0, 2.0, 0.0, false, WidgetHint::Choice, kVoices, 3},
        {"TUNE",    18, -12.0, 12.0, 0.0, true, WidgetHint::Bipolar},
        {"DECAY",   19, 0.0, 1.0, 0.45, false, WidgetHint::Envelope},
        {"TONE",    20, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"PUNCH",   21, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"CLICK",   22, 0.0, 1.0, 0.4, false, WidgetHint::Dial},
        {"DRIVE",   23, 0.0, 1.0, 0.15, false, WidgetHint::Drive},
        {"SWEEP",   24, 0.0, 1.0, 0.35, false, WidgetHint::Dial},
        {"S.DECAY", 25, 5.0, 200.0, 35.0, false, WidgetHint::Envelope},
        {"SUB",     26, 0.0, 1.0, 0.25, false, WidgetHint::Dial},
        {"HPF",     27, 20.0, 300.0, 25.0, false, WidgetHint::Filter},
        {"LPF",     28, 400.0, 18000.0, 16000.0, false, WidgetHint::Filter},
        {"VEL SENS",29, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"PAN",     30, -1.0, 1.0, 0.0, true, WidgetHint::Bipolar},
        {"VOL",     31, -60.0, 0.0, -2.0, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i) norm_[i] = valueToNorm(specs_[i], specs_[i].def);
    mode_ = 3; voice_ = 0;
}

void KickTomModule::recalcTone() {
    hpf_.setHighpass(sr_, normToValue(specs_[11], norm_[11]), 0.707);
    lpf_.setLowpass(sr_, normToValue(specs_[12], norm_[12]), 0.707);
    toneShelf_.setHighShelf(sr_, 1200.0, (norm_[4] - 0.5) * 24.0, 1.0);
    toneDirty_ = false;
}

void KickTomModule::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    bd606_.init(sr_, 0x606606u);
    tom606_.init(sr_, 0x606606u);
    bd808_.prepare(sr_);
    tom808_.prepare(sr_, SimpleX0X::Engine808_Tom::TomModel::Mid);
    bd909_.prepare(sr_);
    tom909_.prepare(sr_, SimpleX0X::Engine909_Tom::TomModel::Low);
    toneDirty_ = true;
    recalcTone();
    reset();
}

void KickTomModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    switch (index) {
        case 0: mode_ = choiceIndex(specs_[0].numChoices, norm_[0]); break;
        case 1: voice_ = choiceIndex(specs_[1].numChoices, norm_[1]); break;
        case 4: case 11: case 12: toneDirty_ = true; break;
        default: break;
    }
}

void KickTomModule::trigger() {
    const double t = normToValue(specs_[2], norm_[2]);
    const double decay = norm_[3];
    const double click = norm_[6];
    const double punch = norm_[5];
    active_ = true;
    sweepEnv_ = 1.0;
    clickEnv_ = 1.0;
    const double pitchRatio = std::pow(2.0, t / 12.0);
    // Tuned resonant tom body (LO/HI TOM) across all modes.
    tomBodyPhase_ = 0.0;
    tomSweepEnv_ = 1.0;
    tomBodyAmp_ = (voice_ == 1 || voice_ == 2) ? 1.0 : 0.0;
    const double baseHz = (voice_ == 0) ? 55.0 : (voice_ == 1 ? 98.0 : 168.0);
    subPhase_ = 0.0;
    subInc_ = baseHz * pitchRatio / sr_;
    subAmp_ = norm_[10];
    switch (mode_) {
        case 0:
        case 1:
            if (voice_ == 0) bd606_.trigger(click, 0.3 + decay * 0.7, t, 0.0);
            else tom606_.trigger(voice_ == 1 ? SynthDrums606::kLowTomSpec : SynthDrums606::kHighTomSpec, decay, static_cast<float>(pitchRatio));
            break;
        case 2:
            if (voice_ == 0) bd808_.trigger(static_cast<float>(velGain_));
            else tom808_.trigger(static_cast<float>(velGain_));
            break;
        default:
            if (voice_ == 0) bd909_.trigger(static_cast<float>(velGain_));
            else tom909_.trigger(static_cast<float>(velGain_));
            break;
    }
}

void KickTomModule::process(const MidiEvent* evts, int n, const float* inL, const float* inR,
                            float* L, float* R, int frames) {
    (void)inL; (void)inR;
    if (toneDirty_) recalcTone();
    const double dt = 1.0 / sr_;
    const double tune = normToValue(specs_[2], norm_[2]);
    const double decay = norm_[3];
    const double tone = norm_[4];
    const double punch = norm_[5];
    const double click = norm_[6];
    const double drive = 1.0 + normToValue(specs_[7], norm_[7]) * 4.0;
    const double sweep = norm_[8];
    const double sdecayMs = normToValue(specs_[9], norm_[9]);
    const double velSens = norm_[13];
    const double pan = normToValue(specs_[14], norm_[14]);
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0);
    const double decayMs = 20.0 + decay * 980.0;
    const double envK = 1.0 - std::exp(-dt / (0.001 * sdecayMs / 6.907755));
    const double gl = vol * std::sqrt(0.5 * (1.0 - pan));
    const double gr = vol * std::sqrt(0.5 * (1.0 + pan));

    for (int e = 0; e < n; ++e)
        if (evts[e].type == MidiEvent::NoteOn && evts[e].b > 0) {
            velGain_ = (1.0 - velSens) + velSens * (evts[e].b / 127.0);
            trigger();
        }

    for (int i = 0; i < frames; ++i) {
        double s = 0.0;
        if (active_) {
            switch (mode_) {
                case 0:
                case 1:
                    s = (voice_ == 0) ? bd606_.process() : tom606_.process();
                    break;
                case 2:
                    s = (voice_ == 0)
                            ? bd808_.processSample(static_cast<float>(tune), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(punch))
                            : tom808_.processSample(static_cast<float>(tune), static_cast<float>(punch), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(click));
                    break;
                default:
                    s = (voice_ == 0)
                            ? bd909_.processSample(static_cast<float>(tune), static_cast<float>(punch), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(punch))
                            : tom909_.processSample(static_cast<float>(tune), static_cast<float>(punch), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(punch));
                    break;
            }
            // Tuned resonant tom body (LO/HI TOM) blended with the mallet click.
            if (tomBodyAmp_ > 0.0) {
                const double baseHz = (voice_ == 1 ? 98.0 : 168.0) * std::pow(2.0, tune / 12.0);
                const double startMul = 1.0 + sweep * 1.6;
                const double mul = 1.0 + (startMul - 1.0) * tomSweepEnv_;
                tomBodyPhase_ += baseHz * mul / sr_;
                if (tomBodyPhase_ >= 1.0) tomBodyPhase_ -= 1.0;
                double body = std::sin(kPi * 2.0 * tomBodyPhase_) * tomBodyAmp_;
                if (mode_ == 1) body = std::round(body * 2048.0) / 2048.0;  // 707 crunch
                s += body * (0.6 + 0.4 * click) * (0.7 + 0.3 * punch);
                tomBodyAmp_ *= std::exp(-dt / (0.001 * decayMs / 6.907755));
                tomSweepEnv_ *= std::exp(-dt / (0.001 * sdecayMs / 6.907755));
                if (tomBodyAmp_ < 1e-4) tomBodyAmp_ = 0.0;
            }
            // SWEEP: downward transient body dip + phase-reset sub reinforcement.
            s *= 1.0 - sweep * 0.5 * sweepEnv_;
            sweepEnv_ = std::max(0.0, sweepEnv_ - envK);
            subPhase_ += subInc_;
            if (subPhase_ >= 1.0) subPhase_ -= 1.0;
            const double sub = std::sin(kPi * 2.0 * subPhase_) * subAmp_ * sweepEnv_;
            // CLICK transient.
            const double clk = noise(rng_) * click * clickEnv_ * 0.5;
            clickEnv_ = std::max(0.0, clickEnv_ - envK);
            s = toneShelf_.process(s);
            s = lpf_.process(hpf_.process(s));
            s = std::tanh((s + sub + clk) * drive);
            if (sweepEnv_ <= 0.0 && subAmp_ <= 0.0 && clickEnv_ <= 0.0 && tomBodyAmp_ <= 0.0 && std::fabs(s) < 1e-6) active_ = false;
        }
        L[i] = static_cast<float>(s * gl);
        R[i] = static_cast<float>(s * gr);
    }
}

void KickTomModule::reset() {
    active_ = false;
    sweepEnv_ = clickEnv_ = 0.0;
    subPhase_ = subInc_ = subAmp_ = 0.0;
    tomBodyPhase_ = tomBodyAmp_ = tomSweepEnv_ = 0.0;
    bd606_.stop(); tom606_.stop();
    bd808_.reset(); tom808_.reset();
    bd909_.reset(); tom909_.reset();
    hpf_.reset(); lpf_.reset(); toneShelf_.reset();
}

}  // namespace expander