#include "TrackInsert.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "Module.h"
#include "ParameterMap.h"

namespace expander {

namespace {
constexpr double kTwoPi = 6.283185307179586476924;
constexpr double kDcR = 0.995;

static const char* kTypeNames[7] = {"SAT", "CRSH", "FOLD", "CHORUS", "PHASER", "FLANGE", "FILTER"};
}  // namespace

const char* TrackInsert::typeName(int type) {
    if (type < 0 || type >= kNumTypes) return "???";
    return kTypeNames[type];
}

TrackInsert::TrackInsert() {
    resetParamsToDefaults(0);  // SAT defaults: OUTPUT=0dB (p_[6]=1.0), MIX=0.0, etc.
}

std::array<ParamSpec, TrackInsert::kNumParams> TrackInsert::paramSpecs(int type) {
    std::array<ParamSpec, kNumParams> specs{};
    switch (type) {
        case 0: {  // SAT: DRIVE, BIAS, WARMTH, TONE, SAG, PUNCH, OUTPUT, MIX
            specs[0] = {"DRIVE",   16, 0.0,   1.0,   0.5,  false, WidgetHint::Dial,    nullptr, 0};
            specs[1] = {"BIAS",    17, -1.0,  1.0,   0.0,  true,  WidgetHint::Bipolar, nullptr, 0};
            specs[2] = {"WARMTH",  18, 0.0,   1.0,   0.5,  false, WidgetHint::Dial,    nullptr, 0};
            specs[3] = {"TONE",    19, 20.0,  18000.0, 5000.0, false, WidgetHint::Filter, nullptr, 0};
            specs[4] = {"SAG",     20, 0.0,   1.0,   0.3,  false, WidgetHint::Dial,    nullptr, 0};
            specs[5] = {"PUNCH",   21, 0.0,   1.0,   0.5,  false, WidgetHint::Dial,    nullptr, 0};
            specs[6] = {"OUTPUT",  22, -60.0, 0.0,   0.0,  false, WidgetHint::Level,   nullptr, 0};
            specs[7] = {"MIX",     23, 0.0,   1.0,   0.0,  false, WidgetHint::Level,   nullptr, 0};  // MIX=0 default (clean bypass)
            break; }
        case 1: {  // CRSH: RATE, BITS, JITTER, FILTER, PRE-HP, DRIVE, OUTPUT, MIX
            specs[0] = {"RATE",    16, 0.0,   1.0,   0.5,  false, WidgetHint::Dial,    nullptr, 0};
            specs[1] = {"BITS",    17, 1.0,   16.0,  8.0,  false, WidgetHint::Dial,    nullptr, 0};
            specs[2] = {"JITTER",  18, 0.0,   1.0,   0.0,  false, WidgetHint::Dial,    nullptr, 0};
            specs[3] = {"FILTER",  19, 20.0,  18000.0, 8000.0, false, WidgetHint::Filter, nullptr, 0};
            specs[4] = {"PRE-HP",  20, 20.0,  1000.0, 100.0, false, WidgetHint::Filter, nullptr, 0};
            specs[5] = {"DRIVE",   21, 0.0,   1.0,   0.5,  false, WidgetHint::Dial,    nullptr, 0};
            specs[6] = {"OUTPUT",  22, -60.0, 0.0,   0.0,  false, WidgetHint::Level,   nullptr, 0};
            specs[7] = {"MIX",     23, 0.0,   1.0,   0.0,  false, WidgetHint::Level,   nullptr, 0};  // MIX=0 default
            break; }
        case 2: {  // FOLD: DRIVE, STAGES, SYM, SHAPE, TONE, SUB, OUTPUT, MIX
            specs[0] = {"DRIVE",   16, 0.0,   1.0,   0.4,  false, WidgetHint::Drive,   nullptr, 0};
            specs[1] = {"STAGES",  17, 1.0,   5.0,   2.0,  false, WidgetHint::Dial,    nullptr, 0};
            specs[2] = {"SYM",     18, -1.0,  1.0,   0.0,  true,  WidgetHint::Bipolar, nullptr, 0};
            specs[3] = {"SHAPE",   19, 0.0,   1.0,   0.5,  false, WidgetHint::Dial,    nullptr, 0};
            specs[4] = {"TONE",    20, 20.0,  18000.0, 6000.0, false, WidgetHint::Filter, nullptr, 0};
            specs[5] = {"SUB",     21, 0.0,   1.0,   0.0,  false, WidgetHint::Dial,    nullptr, 0};
            specs[6] = {"OUTPUT",  22, -60.0, 0.0,   0.0,  false, WidgetHint::Level,   nullptr, 0};
            specs[7] = {"MIX",     23, 0.0,   1.0,   0.0,  false, WidgetHint::Level,   nullptr, 0};  // MIX=0 default
            break; }
        case 3: {  // CHORUS: RATE, DEPTH, DELAY, SPREAD, FEEDBK, HPF, TONE, MIX
            specs[0] = {"RATE",    16, 0.0,   1.0,   0.28, false, WidgetHint::Dial,    nullptr, 0};
            specs[1] = {"DEPTH",   17, 0.0,   1.0,   0.55, false, WidgetHint::Dial,    nullptr, 0};
            specs[2] = {"DELAY",   18, 2.0,   18.0,  5.5,  false, WidgetHint::Dial,    nullptr, 0};
            specs[3] = {"SPREAD",  19, 0.0,   1.0,   0.85, false, WidgetHint::Dial,    nullptr, 0};
            specs[4] = {"FEEDBK",  20, -1.0,  1.0,   0.5,  true,  WidgetHint::Bipolar, nullptr, 0};
            specs[5] = {"HPF",     21, 0.0,   1.0,   0.0,  false, WidgetHint::Filter, nullptr, 0};
            specs[6] = {"TONE",    22, 20.0,  18000.0, 9500.0, false, WidgetHint::Filter, nullptr, 0};
            specs[7] = {"MIX",     23, 0.0,   1.0,   0.5,  false, WidgetHint::Level,   nullptr, 0};
            break; }
        case 4: {  // PHASER: RATE, DEPTH, CENTER, FEEDBK, STAGES, SPREAD, TONE, MIX
            specs[0] = {"RATE",    16, 0.0,   1.0,   0.3,  false, WidgetHint::Dial,    nullptr, 0};
            specs[1] = {"DEPTH",   17, 0.0,   1.0,   0.7,  false, WidgetHint::Dial,    nullptr, 0};
            specs[2] = {"CENTER",  18, 100.0, 4000.0, 800.0, false, WidgetHint::Filter, nullptr, 0};
            specs[3] = {"FEEDBK",  19, -1.0,  1.0,   0.5,  true,  WidgetHint::Bipolar, nullptr, 0};
            specs[4] = {"STAGES",  20, 0.0,   2.0,   1.0,  false, WidgetHint::Choice,  nullptr, 3};  // 2/4/6
            specs[5] = {"SPREAD",  21, 0.0,   1.0,   0.0,  false, WidgetHint::Dial,    nullptr, 0};
            specs[6] = {"TONE",    22, 20.0,  18000.0, 8000.0, false, WidgetHint::Filter, nullptr, 0};
            specs[7] = {"MIX",     23, 0.0,   1.0,   0.5,  false, WidgetHint::Level,   nullptr, 0};
            break; }
        case 5: {  // FLANGE: RATE, DEPTH, MANUAL, FEEDBK, SPREAD, HPF, DAMP, MIX
            specs[0] = {"RATE",    16, 0.0,   1.0,   0.3,  false, WidgetHint::Dial,    nullptr, 0};
            specs[1] = {"DEPTH",   17, 0.0,   1.0,   0.7,  false, WidgetHint::Dial,    nullptr, 0};
            specs[2] = {"MANUAL",  18, 0.0,   1.0,   0.0,  false, WidgetHint::Dial,    nullptr, 0};
            specs[3] = {"FEEDBK",  19, -1.0,  1.0,   0.7,  true,  WidgetHint::Bipolar, nullptr, 0};
            specs[4] = {"SPREAD",  20, 0.0,   1.0,   0.0,  false, WidgetHint::Dial,    nullptr, 0};
            specs[5] = {"HPF",     21, 20.0,  1000.0, 100.0, false, WidgetHint::Filter, nullptr, 0};
            specs[6] = {"DAMP",    22, 0.0,   1.0,   0.25, false, WidgetHint::Dial,    nullptr, 0};
            specs[7] = {"MIX",     23, 0.0,   1.0,   0.5,  false, WidgetHint::Level,   nullptr, 0};
            break; }
        case 6: {  // FILTER: CUTOFF, RESO, MODE, DRIVE, LFO SPD, LFO AMT, SPREAD, MIX
            specs[0] = {"CUTOFF",  16, 20.0,  18000.0, 1200.0, false, WidgetHint::Filter, nullptr, 0};
            specs[1] = {"RESO",    17, 0.5,   8.5,   1.4,   false, WidgetHint::Filter,   nullptr, 0};
            specs[2] = {"MODE",    18, 0.0,   3.0,   0.0,  false, WidgetHint::Choice,  nullptr, 4};  // LPF/BPF/HPF/NOTCH
            specs[3] = {"DRIVE",   19, 0.0,   1.0,   0.5,  false, WidgetHint::Drive,   nullptr, 0};
            specs[4] = {"LFO SPD", 20, 0.0,   1.0,   0.2,  false, WidgetHint::Dial,    nullptr, 0};
            specs[5] = {"LFO AMT", 21, -1.0,  1.0,   0.0,  true,  WidgetHint::Bipolar, nullptr, 0};
            specs[6] = {"SPREAD",  22, 0.0,   1.0,   0.5,  false, WidgetHint::Dial,    nullptr, 0};
            specs[7] = {"MIX",     23, 0.0,   1.0,   0.5,  false, WidgetHint::Level,   nullptr, 0};
            break; }
    }
    return specs;
}

void TrackInsert::prepare(double sampleRate) {
    sr_ = sampleRate;
    lpfL_.setLowpass(sr_, 5000.0, 1.0);
    lpfR_.setLowpass(sr_, 5000.0, 1.0);
    hpfL_.setHighpass(sr_, 20.0, 0.707);
    hpfR_.setHighpass(sr_, 20.0, 0.707);
    // Chorus/Flanger delay: max 30ms @ 48k = 1440 samples.
    const int maxDelay = static_cast<int>(sr_ * 0.03) + 4;
    delayL_.assign(static_cast<size_t>(maxDelay), 0.0f);
    delayR_.assign(static_cast<size_t>(maxDelay), 0.0f);
    delayWrite_ = 0;
    reset();
}

void TrackInsert::setType(int type) {
    type_ = std::clamp(type, 0, kNumTypes - 1);
    resetParamsToDefaults(type_);
    lpfL_.setLowpass(sr_, 20000.0, 1.0);
    lpfR_.setLowpass(sr_, 20000.0, 1.0);
    hpfL_.setHighpass(sr_, 20.0, 0.707);
    hpfR_.setHighpass(sr_, 20.0, 0.707);
    std::fill(delayL_.begin(), delayL_.end(), 0.0f);
    std::fill(delayR_.begin(), delayR_.end(), 0.0f);
    delayWrite_ = 0;
    fbLpL_ = 0.0; fbLpR_ = 0.0;
    fbStateL_ = 0.0; fbStateR_ = 0.0;
    phaserLfo_ = 0.0;
    chorusPhaseL_ = 0.0; chorusPhaseR_ = 0.0;
    flangePhase_ = 0.0;
    filterLfo_ = 0.0;
    std::fill(std::begin(apLX1_), std::end(apLX1_), 0.0);
    std::fill(std::begin(apLY1_), std::end(apLY1_), 0.0);
    std::fill(std::begin(apRX1_), std::end(apRX1_), 0.0);
    std::fill(std::begin(apRY1_), std::end(apRY1_), 0.0);
    dcLx1_ = dcLy1_ = 0.0; dcRx1_ = dcRy1_ = 0.0;
    crushRng_ = 0x12345678u;
    crushCounterL_ = crushCounterR_ = 0;
    crushHoldL_ = crushHoldR_ = 0.0;
}

void TrackInsert::setBypass(bool b) { bypass_ = b; }

void TrackInsert::setParam(int slot, double norm) {
    if (slot < 0 || slot >= kNumParams) return;
    p_[static_cast<size_t>(slot)] = std::clamp(norm, 0.0, 1.0);
}

double TrackInsert::param(int slot) const {
    if (slot < 0 || slot >= kNumParams) return 0.0;
    return p_[static_cast<size_t>(slot)];
}

void TrackInsert::setAmount(double amount) {
    amount_ = std::clamp(amount, 0.0, 1.0);
    // Amount drives the MIX/wet param so that turning up STRIP INS engages
    // the insert output. For SAT/CRUSH/FOLD this also serves as the legacy
    // drive control (amount > 0 bypasses the early-return guard).
    p_[7] = amount_;
}

void TrackInsert::resetParamsToDefaults(int type) {
    const std::array<ParamSpec, kNumParams> specs = paramSpecs(type);
    for (int i = 0; i < kNumParams; ++i)
        p_[static_cast<size_t>(i)] = valueToNorm(specs[static_cast<size_t>(i)], specs[static_cast<size_t>(i)].def);
}

double TrackInsert::dcBlock(double x, double& x1, double& y1) {
    const double y = x - x1 + kDcR * y1;
    x1 = x;
    y1 = y;
    return y;
}

double TrackInsert::wavefold(double x, double fold) {
    const double drive = 1.0 + fold * 14.0;
    x *= drive;
    if (x > 1.0) x = 2.0 - x;
    if (x < -1.0) x = -2.0 - x;
    if (x > 1.0) x = 2.0 - x;
    if (x < -1.0) x = -2.0 - x;
    x = std::tanh(x);
    return x * (0.65 + 0.35 * (1.0 - fold * 0.5));
}

double TrackInsert::oscSine(double phase) { return std::sin(kTwoPi * phase); }
double TrackInsert::oscTri(double phase) {
    return (phase < 0.5) ? (4.0 * phase - 1.0) : (3.0 - 4.0 * phase);
}
double TrackInsert::oscSaw(double phase) { return 2.0 * phase - 1.0; }
double TrackInsert::oscSqr(double phase) { return (phase < 0.5) ? 1.0 : -1.0; }

void TrackInsert::reset() {
    lpfL_.setLowpass(sr_, 20000.0, 1.0);
    lpfR_.setLowpass(sr_, 20000.0, 1.0);
    hpfL_.setHighpass(sr_, 20.0, 0.707);
    hpfR_.setHighpass(sr_, 20.0, 0.707);
    std::fill(delayL_.begin(), delayL_.end(), 0.0f);
    std::fill(delayR_.begin(), delayR_.end(), 0.0f);
    delayWrite_ = 0;
    fbLpL_ = 0.0; fbLpR_ = 0.0;
    fbStateL_ = 0.0; fbStateR_ = 0.0;
    phaserLfo_ = 0.0;
    chorusPhaseL_ = 0.0; chorusPhaseR_ = 0.0;
    flangePhase_ = 0.0;
    filterLfo_ = 0.0;
    std::fill(std::begin(apLX1_), std::end(apLX1_), 0.0);
    std::fill(std::begin(apLY1_), std::end(apLY1_), 0.0);
    std::fill(std::begin(apRX1_), std::end(apRX1_), 0.0);
    std::fill(std::begin(apRY1_), std::end(apRY1_), 0.0);
    dcLx1_ = dcLy1_ = 0.0; dcRx1_ = dcRy1_ = 0.0;
    crushRng_ = 0x12345678u;
    crushCounterL_ = crushCounterR_ = 0;
    crushHoldL_ = crushHoldR_ = 0.0;
}

void TrackInsert::process(float* L, float* R, int frames) {
    process(L, R, L, R, frames);
}

void TrackInsert::process(float* inL, float* inR, float* outL, float* outR, int frames) {
    if (!inL || !inR || !outL || !outR || frames <= 0) return;

    // True 0% bypass: if bypass engaged or MIX at 0, pass input bit-for-bit.
    if (bypass_ || p_[7] <= 1e-6) {
        for (int i = 0; i < frames; ++i) {
            outL[i] = inL[i];
            outR[i] = inR[i];
        }
        return;
    }

    const double dt = 1.0 / sr_;
    const double mix = p_[7];
    const double dryWetW = mix;   // wet gain
    const double dryWetD = 1.0 - mix;  // dry gain
    // OUTPUT gain (-60..0 dB) applies only to SAT/CRUSH/FOLD.
    // CHORUS/PHASER/FLANGE/FILTER use slot 6 for TONE/DAMP/SPREAD (0..1 normalized),
    // so keep vol = 1.0 there (no output attenuation from that param).
    double vol = 1.0;
    if (type_ <= 2) {
        const double outDb = -60.0 + p_[6] * 60.0;
        vol = (outDb <= -59.9) ? 0.0 : std::pow(10.0, outDb / 20.0);
    }

    switch (type_) {
        case 0: {  // SAT: Analog Saturator
            const double drive = 1.0 + p_[0] * 8.0;
            const double bias = -1.0 + p_[1] * 2.0;
            const double warmth = p_[2];
            const double toneHz = 20.0 * std::pow(900.0, p_[3]);
            const double sag = p_[4];
            const double punch = p_[5];
            lpfL_.setLowpass(sr_, std::clamp(toneHz, 20.0, 0.42 * sr_), 1.0 + warmth * 4.0);
            lpfR_.setLowpass(sr_, std::clamp(toneHz, 20.0, 0.42 * sr_), 1.0 + warmth * 4.0);
            for (int i = 0; i < frames; ++i) {
                double l = inL[i], r = inR[i];
                // Bias + DC blocker
                l = dcBlock(l + bias, dcLx1_, dcLy1_);
                r = dcBlock(r + bias, dcRx1_, dcRy1_);
                // Drive + soft clip
                l = std::tanh(l * drive);
                r = std::tanh(r * drive);
                // Filter
                l = lpfL_.process(l);
                r = lpfR_.process(r);
                // Sag + punch (dynamic)
                const double dyn = std::fabs(l) + std::fabs(r);
                l *= (1.0 - sag * 0.5 + punch * dyn);
                r *= (1.0 - sag * 0.5 + punch * dyn);
                l = std::tanh(l * vol);
                r = std::tanh(r * vol);
                outL[i] = static_cast<float>(inL[i] * dryWetD + l * dryWetW);
                outR[i] = static_cast<float>(inR[i] * dryWetD + r * dryWetW);
            }
            break; }
        case 1: {  // CRSH: Bitcrusher / Decimator
            const double rate = 1.0 + p_[0] * (sr_ / 100.0 - 1.0);  // decimation ratio
            const long bitsRaw = std::lround(16.0 - p_[1] * 13.0);
            const int bits = static_cast<int>(std::clamp<double>(static_cast<double>(bitsRaw), 1.0, 16.0));
            const double jitter = p_[2];
            const double filterHz = 20.0 * std::pow(900.0, p_[3]);
            const double preHpHz = 20.0 * std::pow(50.0, p_[4]);
            const double drive = 1.0 + p_[5] * 10.0;
            hpfL_.setHighpass(sr_, std::clamp(preHpHz, 20.0, 0.42 * sr_), 0.707);
            hpfR_.setHighpass(sr_, std::clamp(preHpHz, 20.0, 0.42 * sr_), 0.707);
            lpfL_.setLowpass(sr_, std::clamp(filterHz, 20.0, 0.42 * sr_), 1.0);
            lpfR_.setLowpass(sr_, std::clamp(filterHz, 20.0, 0.42 * sr_), 1.0);
            const double qStep = 1.0 / (std::pow(2.0, bits - 1));
            for (int i = 0; i < frames; ++i) {
                double rawL = inL[i], rawR = inR[i];
                double l = hpfL_.process(rawL);
                double r = hpfR_.process(rawR);
                l = std::tanh(l * drive);
                r = std::tanh(r * drive);
                // Compute decimator step with optional jitter perturbation (xorshift32).
                double stepRate = rate;
                if (jitter > 1e-6) {
                    crushRng_ ^= crushRng_ << 13;
                    crushRng_ ^= crushRng_ >> 17;
                    crushRng_ ^= crushRng_ << 5;
                    const double rSigned = (static_cast<double>(crushRng_) / 4294967296.0) * 2.0 - 1.0;
                    stepRate = rate * (1.0 + jitter * 0.5 * rSigned);
                    if (stepRate < 1.0) stepRate = 1.0;
                }
                const int step = std::max(1, (int)std::lround(stepRate));
                if (crushCounterL_ <= 0) {
                    crushCounterL_ = step;
                    double qL = std::fabs(rawL) < 1e-4 ? 0.0 : std::round(l / qStep) * qStep;
                    crushHoldL_ = std::clamp(qL, -1.0, 1.0);
                }
                if (crushCounterR_ <= 0) {
                    crushCounterR_ = step;
                    double qR = std::fabs(rawR) < 1e-4 ? 0.0 : std::round(r / qStep) * qStep;
                    crushHoldR_ = std::clamp(qR, -1.0, 1.0);
                }
                --crushCounterL_; --crushCounterR_;
                l = crushHoldL_; r = crushHoldR_;
                // Post-filter + soft output gain, blended wet/dry while keeping
                // the 1e-4 silence deadzone (sub-deadzone input -> exact zero).
                l = lpfL_.process(l);
                r = lpfR_.process(r);
                l *= vol; r *= vol;
                // Preserve silence deadzone: below-deadzone input -> exact zero.
                if (std::fabs(rawL) < 1e-4) outL[i] = 0.0f;
                else outL[i] = static_cast<float>(l * dryWetW + inL[i] * dryWetD);
                if (std::fabs(rawR) < 1e-4) outR[i] = 0.0f;
                else outR[i] = static_cast<float>(r * dryWetW + inR[i] * dryWetD);
            }
            break; }
        case 2: {  // FOLD: West-Coast Wavefolder
            const double drive = 1.0 + p_[0] * 20.0;
            const int stages = std::clamp(static_cast<int>(std::lround(1.0 + p_[1] * 4.0)), 1, 5);
            const double sym = -1.0 + p_[2] * 2.0;
            const double shape = p_[3];
            const double toneHz = 20.0 * std::pow(900.0, p_[4]);
            const double sub = p_[5];
            lpfL_.setLowpass(sr_, std::clamp(toneHz, 20.0, 0.42 * sr_), 1.0);
            lpfR_.setLowpass(sr_, std::clamp(toneHz, 20.0, 0.42 * sr_), 1.0);
            for (int i = 0; i < frames; ++i) {
                double l = inL[i], r = inR[i];
                l += sym * 0.3;
                r += sym * 0.3;
                for (int s = 0; s < stages; ++s) {
                    l = wavefold(l, drive * 0.2 + shape * 0.1);
                    r = wavefold(r, drive * 0.2 + shape * 0.1);
                }
                l = std::tanh(l * (1.0 + sub));
                r = std::tanh(r * (1.0 + sub));
                l = lpfL_.process(l);
                r = lpfR_.process(r);
                l *= vol; r *= vol;
                outL[i] = static_cast<float>(l * dryWetW + inL[i] * dryWetD);
                outR[i] = static_cast<float>(r * dryWetW + inR[i] * dryWetD);
            }
            break; }
        case 3: {  // CHORUS: True Lush Juno/BBD Stereo
            const double rateHz = 0.08 + p_[0] * p_[0] * 2.5;   // ~0.08..2.58 Hz
            const double depthSec = p_[1] * 0.0022;             // 0..2.2 ms
            const double delayMs = 2.0 + p_[2] * 16.0;          // 2..18 ms base
            const double spread = p_[3];
            const double feedback = (-1.0 + p_[4] * 2.0) * 0.7; // clamp to +/-0.7
            const double hpfHz = 70.0 * std::pow(100.0, p_[5]); // 70..7000 Hz
            const double toneHz = 20.0 * std::pow(900.0, p_[6]);
            const double mix = p_[7];
            const double k = kTwoPi * rateHz * dt;
            const int delaySize = static_cast<int>(delayL_.size());
            hpfL_.setHighpass(sr_, std::clamp(hpfHz, 20.0, 0.42 * sr_), 0.707);
            hpfR_.setHighpass(sr_, std::clamp(hpfHz, 20.0, 0.42 * sr_), 0.707);
            lpfL_.setLowpass(sr_, std::clamp(toneHz, 20.0, 0.42 * sr_), 1.0);
            lpfR_.setLowpass(sr_, std::clamp(toneHz, 20.0, 0.42 * sr_), 1.0);
            for (int i = 0; i < frames; ++i) {
                chorusPhaseL_ += k;
                while (chorusPhaseL_ >= kTwoPi) chorusPhaseL_ -= kTwoPi;
                // Antiphase/quadrature: R lags L by spread * PI
                double phaseR = chorusPhaseL_ + spread * M_PI;
                while (phaseR >= kTwoPi) phaseR -= kTwoPi;
                while (phaseR < 0.0) phaseR += kTwoPi;
                const double modL = std::sin(chorusPhaseL_) * depthSec * sr_;
                const double modR = std::sin(phaseR) * depthSec * sr_;
                const double baseD = delayMs * 0.001 * sr_;
                double readPosL = static_cast<double>(delayWrite_) - baseD - modL;
                double readPosR = static_cast<double>(delayWrite_) - baseD - modR;
                while (readPosL < 0) readPosL += delaySize;
                while (readPosR < 0) readPosR += delaySize;
                while (readPosL >= delaySize) readPosL -= delaySize;
                while (readPosR >= delaySize) readPosR -= delaySize;
                const int i0L = (int)readPosL; const int i1L = (i0L + 1) % delaySize;
                const double fL = readPosL - i0L;
                const double sL = delayL_[static_cast<size_t>(i0L)] * (1.0 - fL) +
                                  delayL_[static_cast<size_t>(i1L)] * fL;
                const int i0R = (int)readPosR; const int i1R = (i0R + 1) % delaySize;
                const double fR = readPosR - i0R;
                const double sR = delayR_[static_cast<size_t>(i0R)] * (1.0 - fR) +
                                  delayR_[static_cast<size_t>(i1R)] * fR;
                // HPF only on the wet buffer (never starving dry bass), LPF on wet.
                double wL = hpfL_.process(static_cast<float>(sL));
                double wR = hpfR_.process(static_cast<float>(sR));
                wL = lpfL_.process(wL);
                wR = lpfR_.process(wR);
                // Feedback into delay line.
                double fbL = inL[i] + wL * feedback;
                double fbR = inR[i] + wR * feedback;
                delayL_[static_cast<size_t>(delayWrite_)] = static_cast<float>(fbL);
                delayR_[static_cast<size_t>(delayWrite_)] = static_cast<float>(fbR);
                delayWrite_ = (delayWrite_ + 1) % delaySize;
                // Clean dry + stereo wet blend.
                outL[i] = static_cast<float>(inL[i] * (1.0 - mix) + wL * mix);
                outR[i] = static_cast<float>(inR[i] * (1.0 - mix) + wR * mix);
            }
            break; }
        case 4: {  // PHASER: True Allpass-Cascade
            const double rateHz = 0.05 + p_[0] * p_[0] * 4.0;   // ~0.05..4.05 Hz
            const double depth = p_[1];
            const double centerHz = 100.0 * std::pow(40.0, p_[2]);
            const double feedback = (-1.0 + p_[3] * 2.0) * 0.85; // clamp to +/-0.85
            const int stages = 2 + static_cast<int>(std::lround(p_[4] * 2.0)) * 2;  // 2,4,6
            const double spread = p_[5];
            const double toneHz = 20.0 * std::pow(900.0, p_[6]);
            const double mix = p_[7];
            const double k = kTwoPi * rateHz * dt;
            lpfL_.setLowpass(sr_, std::clamp(toneHz, 20.0, 0.42 * sr_), 0.707);
            lpfR_.setLowpass(sr_, std::clamp(toneHz, 20.0, 0.42 * sr_), 0.707);
            for (int i = 0; i < frames; ++i) {
                phaserLfo_ += k;
                while (phaserLfo_ >= kTwoPi) phaserLfo_ -= kTwoPi;
                const double mod = std::sin(phaserLfo_) * depth * 0.5 + 0.5;
                const double freqL = centerHz * std::pow(2.0, mod * 2.0);
                const double freqR = centerHz * std::pow(2.0, mod * 2.0 + spread * 0.5);
                // Inject feedback (soft-limited) ONLY into stage 0 input.
                double xL = inL[i] + std::tanh(fbStateL_ * feedback);
                double xR = inR[i] + std::tanh(fbStateR_ * feedback);
                // Cascade ALL stages as pure unity-gain 1st-order bilinear allpasses.
                for (int s = 0; s < stages; ++s) {
                    const double fL = std::clamp(freqL * (1.0 + s * 0.3), 20.0, 0.42 * sr_);
                    const double fR = std::clamp(freqR * (1.0 + s * 0.3), 20.0, 0.42 * sr_);
                    const double tL = M_PI * fL / sr_;
                    const double tR = M_PI * fR / sr_;
                    const double aL = (1.0 - tL) / (1.0 + tL);
                    const double aR = (1.0 - tR) / (1.0 + tR);
                    double tl = -aL * xL + apLX1_[s] + aL * apLY1_[s];
                    apLX1_[s] = xL; apLY1_[s] = tl;
                    xL = tl;
                    double tr = -aR * xR + apRX1_[s] + aR * apRY1_[s];
                    apRX1_[s] = xR; apRY1_[s] = tr;
                    xR = tr;
                }
                // Store final stage output as feedback state.
                fbStateL_ = xL;
                fbStateR_ = xR;
                // Sum wet = 0.5 * (in + x) once after the loop, filter, blend dry/wet via MIX.
                double wetL = 0.5 * (inL[i] + xL);
                double wetR = 0.5 * (inR[i] + xR);
                wetL = lpfL_.process(wetL);
                wetR = lpfR_.process(wetR);
                outL[i] = static_cast<float>(inL[i] * (1.0 - mix) + wetL * mix);
                outR[i] = static_cast<float>(inR[i] * (1.0 - mix) + wetR * mix);
            }
            break; }
        case 5: {  // FLANGE: Bright Smooth Stereo Feedback Flanger
            const double rateHz = 0.04 + p_[0] * p_[0] * 2.5;   // ~0.04..2.54 Hz
            const double depthSec = p_[1] * 0.004;              // 0..4 ms delay modulation
            const double manualMs = 0.3 + p_[2] * 5.7;          // 0.3..6.0 ms
            const double feedback = (-1.0 + p_[3] * 2.0) * 0.85; // clamp to +/-0.85
            const double spread = p_[4];
            const double hpfHz = 20.0 * std::pow(50.0, p_[5]);
            const double damp = p_[6];
            const double mix = p_[7];
            const double k = kTwoPi * rateHz * dt;
            const int delaySize = static_cast<int>(delayL_.size());
            hpfL_.setHighpass(sr_, std::clamp(hpfHz, 20.0, 0.42 * sr_), 0.707);
            hpfR_.setHighpass(sr_, std::clamp(hpfHz, 20.0, 0.42 * sr_), 0.707);
            // DAMP: 0 = bright (16000 Hz), 1 = dark (1200 Hz).
            const double dampHz = 1200.0 + 14800.0 * (1.0 - damp);
            lpfL_.setLowpass(sr_, std::clamp(dampHz, 20.0, 0.42 * sr_), 1.0);
            lpfR_.setLowpass(sr_, std::clamp(dampHz, 20.0, 0.42 * sr_), 1.0);
            for (int i = 0; i < frames; ++i) {
                flangePhase_ += k;
                while (flangePhase_ >= kTwoPi) flangePhase_ -= kTwoPi;
                const double lfo = 0.5 * (1.0 + std::sin(flangePhase_));
                const double modDepthSec = depthSec * lfo;  // smooth 0..depthSec
                const double baseD = manualMs * 0.001 * sr_;
                double readPosL = static_cast<double>(delayWrite_) - baseD - modDepthSec * sr_;
                double readPosR = static_cast<double>(delayWrite_) - baseD - modDepthSec * sr_ + spread * 0.001 * sr_;
                while (readPosL < 0) readPosL += delaySize;
                while (readPosR < 0) readPosR += delaySize;
                while (readPosL >= delaySize) readPosL -= delaySize;
                while (readPosR >= delaySize) readPosR -= delaySize;
                const int i0L = (int)readPosL; const int i1L = (i0L + 1) % delaySize;
                const double fL = readPosL - i0L;
                const double sL = delayL_[static_cast<size_t>(i0L)] * (1.0 - fL) +
                                  delayL_[static_cast<size_t>(i1L)] * fL;
                const int i0R = (int)readPosR; const int i1R = (i0R + 1) % delaySize;
                const double fR = readPosR - i0R;
                const double sR = delayR_[static_cast<size_t>(i0R)] * (1.0 - fR) +
                                  delayR_[static_cast<size_t>(i1R)] * fR;
                double l = inL[i], r = inR[i];
                l = hpfL_.process(l);
                r = hpfR_.process(r);
                l += sL * feedback;
                r += sR * feedback;
                delayL_[static_cast<size_t>(delayWrite_)] = static_cast<float>(l);
                delayR_[static_cast<size_t>(delayWrite_)] = static_cast<float>(r);
                delayWrite_ = (delayWrite_ + 1) % delaySize;
                l = lpfL_.process(static_cast<float>(sL));
                r = lpfR_.process(static_cast<float>(sR));
                // Clean dry + wet blend via MIX.
                outL[i] = static_cast<float>(inL[i] * (1.0 - mix) + l * mix);
                outR[i] = static_cast<float>(inR[i] * (1.0 - mix) + r * mix);
            }
            break; }
        case 6: {  // FILTER: Stereo Resonant SVF/Biquad Filter + Drive
            const double cutoffHz = 20.0 * std::pow(900.0, p_[0]);
            const double reso = p_[1];
            const int mode = std::clamp(static_cast<int>(std::lround(p_[2] * 3.999)), 0, 3);
            const double drive = 1.0 + p_[3] * 20.0;
            const double lfoRateHz = 0.05 + p_[4] * p_[4] * 6.0;   // ~0.05..6.05 Hz
            const double lfoAmt = -1.0 + p_[5] * 2.0;
            const double spread = p_[6];
            const double k = kTwoPi * lfoRateHz * dt;
            lpfL_.setLowpass(sr_, std::clamp(cutoffHz, 20.0, 0.42 * sr_), std::clamp(reso, 0.5, 8.5));
            lpfR_.setLowpass(sr_, std::clamp(cutoffHz * (1.0 + spread * 0.5), 20.0, 0.42 * sr_), std::clamp(reso, 0.5, 8.5));
            hpfL_.setHighpass(sr_, std::clamp(cutoffHz, 20.0, 0.42 * sr_), std::clamp(reso, 0.5, 8.5));
            hpfR_.setHighpass(sr_, std::clamp(cutoffHz * (1.0 + spread * 0.5), 20.0, 0.42 * sr_), std::clamp(reso, 0.5, 8.5));
            for (int i = 0; i < frames; ++i) {
                filterLfo_ += k;
                while (filterLfo_ >= kTwoPi) filterLfo_ -= kTwoPi;
                const double lfoMod = std::sin(filterLfo_) * lfoAmt * 0.5;
                // LFO modulates cutoff (octaves), clamped to Nyquist.
                const double modCutL = std::clamp(cutoffHz * std::pow(2.0, lfoMod * 3.0), 20.0, 0.42 * sr_);
                const double modCutR = std::clamp(cutoffHz * (1.0 + spread * 0.5) * std::pow(2.0, lfoMod * 3.0), 20.0, 0.42 * sr_);
                lpfL_.setLowpass(sr_, modCutL, std::clamp(reso, 0.5, 8.5));
                lpfR_.setLowpass(sr_, modCutR, std::clamp(reso, 0.5, 8.5));
                hpfL_.setHighpass(sr_, std::clamp(cutoffHz, 20.0, 0.42 * sr_), std::clamp(reso, 0.5, 8.5));
                hpfR_.setHighpass(sr_, std::clamp(cutoffHz * (1.0 + spread * 0.5), 20.0, 0.42 * sr_), std::clamp(reso, 0.5, 8.5));
                double l = inL[i], r = inR[i];
                l = std::tanh(l * drive);
                r = std::tanh(r * drive);
                double fl = lpfL_.process(l);
                double fr = lpfR_.process(r);
                double hl = hpfL_.process(l);
                double hr = hpfR_.process(r);
                double outLf = 0.0, outRf = 0.0;
                switch (mode) {
                    case 0: outLf = fl; outRf = fr; break;           // LPF
                    case 1: {  // BPF: cascaded HP + LP
                        outLf = hl - fl; outRf = hr - fr; break;
                    }
                    case 2: outLf = hl; outRf = hr; break;           // HPF
                    case 3: outLf = l - fl; outRf = r - fr; break;   // NOTCH
                }
                outLf *= vol; outRf *= vol;
                outL[i] = static_cast<float>(outLf * dryWetW + inL[i] * dryWetD);
                outR[i] = static_cast<float>(outRf * dryWetW + inR[i] * dryWetD);
            }
            break; }
    }
}

}  // namespace expander
