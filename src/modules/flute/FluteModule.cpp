#include "FluteModule.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ParameterMap.h"

namespace expander {

namespace {
constexpr double kPi = 3.14159265358979323846;

double midiHz(int note) { return 440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0); }

// Cubic (Catmull-Rom) fractional-delay read `len` samples behind `write`
// in a circular buffer of size N. Pure function of the buffer: no state.
template <int N>
double readCubic(const std::array<float, N>& buf, int write, double len) {
    double rp = static_cast<double>(write) - len;
    while (rp < 0.0) rp += static_cast<double>(N);
    while (rp >= static_cast<double>(N)) rp -= static_cast<double>(N);
    const int i1 = static_cast<int>(std::floor(rp));
    const double frac = rp - static_cast<double>(i1);
    auto at = [&](int i) {
        int w = i % N;
        if (w < 0) w += N;
        return static_cast<double>(buf[static_cast<size_t>(w)]);
    };
    const double y0 = at(i1 - 1), y1 = at(i1), y2 = at(i1 + 1), y3 = at(i1 + 2);
    const double f2 = frac * frac, f3 = f2 * frac;
    return 0.5 * ((2.0 * y1) + (-y0 + y2) * frac +
                  (2.0 * y0 - 5.0 * y1 + 4.0 * y2 - y3) * f2 +
                  (-y0 + 3.0 * y1 - 3.0 * y2 + y3) * f3);
}

// Freeverb-style all-pass step on a fixed ring (used by the DIFFUSER):
// out = -x + bufout; buf = x + bufout*g. Write index handled by caller.
double allpassStep(std::array<float, 512>& buf, int readIdx, int writeIdx, double x, double g) {
    const double bufout = buf[static_cast<size_t>(readIdx)];
    const double out = -x + bufout;
    buf[static_cast<size_t>(writeIdx)] = static_cast<float>(x + bufout * g);
    return out;
}

double sanitize(double x) { return std::isfinite(x) ? std::clamp(x, -4.0, 4.0) : 0.0; }
}  // namespace

FluteModule::FluteModule() {
    specs_[0] = {"BREATH",   16, 0.0,   1.0,    0.70,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[1] = {"STEAM",    17, 0.0,   1.0,    0.40,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[2] = {"NOISE",    18, 0.0,   1.0,    0.35,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[3] = {"OVERBLOW", 19, 0.0,   1.0,    0.0,   false, WidgetHint::Dial,     nullptr, 0};
    specs_[4] = {"DAMPING",  20, 0.0,   1.0,    0.40,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[5] = {"VIB RATE", 21, 0.5,   12.0,   4.8,   false, WidgetHint::Dial,     nullptr, 0};
    specs_[6] = {"VIB AMT",  22, 0.0,   1.0,    0.20,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[7] = {"OCTAVE",   23, -2.0,  2.0,    0.0,   true,  WidgetHint::Bipolar,  nullptr, 0};
    specs_[8]  = {"ATK",    78, 2.0,   500.0,  35.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[9]  = {"DEC",    79, 5.0,   2000.0, 250.0, false, WidgetHint::Envelope, nullptr, 0};
    specs_[10] = {"SUS",    80, 0.0,   100.0,  85.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[11] = {"REL",    81, 10.0,  3000.0, 250.0, false, WidgetHint::Envelope, nullptr, 0};
    specs_[12] = {"CUTOFF", 82, 20.0,  18000.0, 18000.0, false, WidgetHint::Filter, nullptr, 0};
    specs_[13] = {"RESO",   83, 0.5,   8.5,    0.707, false, WidgetHint::Filter,   nullptr, 0};
    specs_[14] = {"WIDTH",  84, 0.0,   1.0,    0.30,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[15] = {"VOL",    85, -60.0, 0.0,    0.0,   false, WidgetHint::Level,    nullptr, 0};
    for (int i = 0; i < 16; ++i) norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
}

void FluteModule::seedFilter() {
    cutSmooth_ = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resSmooth_ = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
    lpfL_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
    lpfR_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
    lpfL_.reset();
    lpfR_.reset();
}

void FluteModule::prepare(double sampleRate, int) {
    sr_ = sampleRate;
    reset();
}

void FluteModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
}

int FluteModule::allocVoice(int note) {
    // (a) Same-note retrigger: reuse the most recent voice on this note.
    int best = -1;
    uint64_t bestAge = 0;
    for (int i = 0; i < kVoices; ++i) {
        const Voice& v = voices_[static_cast<size_t>(i)];
        if (v.stage != 0 && v.note == note && v.age >= bestAge) {
            best = i;
            bestAge = v.age;
        }
    }
    if (best >= 0) return best;
    // First idle voice.
    for (int i = 0; i < kVoices; ++i)
        if (voices_[static_cast<size_t>(i)].stage == 0) return i;
    // (b) Tail voices first, then releasing voices (quietest envelope).
    for (int i = 0; i < kVoices; ++i)
        if (voices_[static_cast<size_t>(i)].stage == 5) return i;
    best = -1;
    double bestEnv = 2.0;
    for (int i = 0; i < kVoices; ++i) {
        const Voice& v = voices_[static_cast<size_t>(i)];
        if (v.stage == 4 && v.env < bestEnv) {
            best = i;
            bestEnv = v.env;
        }
    }
    if (best >= 0) return best;
    // (c) All voices held (stages 1..3): steal the newest held voice that
    // is NOT the lowest note, so a held bass/root is never stolen by
    // melody lines. Fall back to the quietest held voice.
    int lowestNote = 127;
    for (const auto& v : voices_) lowestNote = std::min(lowestNote, v.note);
    best = -1;
    bestAge = 0;
    for (int i = 0; i < kVoices; ++i) {
        const Voice& v = voices_[static_cast<size_t>(i)];
        if (v.note > lowestNote && v.age >= bestAge) {
            best = i;
            bestAge = v.age;
        }
    }
    if (best >= 0) return best;
    best = 0;
    bestEnv = 2.0;
    for (int i = 0; i < kVoices; ++i) {
        const double e = voices_[static_cast<size_t>(i)].env;
        if (e < bestEnv) {
            best = i;
            bestEnv = e;
        }
    }
    return best;
}

void FluteModule::clearVoice(Voice& vc) {
    vc.bore.fill(0.0f);
    vc.bore2.fill(0.0f);
    vc.apL.fill(0.0f);
    vc.apR.fill(0.0f);
    vc.boreWrite = 0;
    vc.bore2Write = 0;
    vc.apWrite = 0;
    vc.boreLp = vc.boreLp2 = 0.0;
    vc.dcState = vc.dcState2 = 0.0;
    vc.svfLowA = vc.svfBandA = 0.0;
    vc.svfLowB = vc.svfBandB = 0.0;
    vc.flowPhase = 0.0;
    vc.vibFade = 0.0;
    vc.sideHpState = 0.0;
    vc.sideCov = 0.0;
    vc.sideVar = 0.0;
    vc.chiff = 0.0;
    vc.env = 0.0;
    vc.tailGain = 1.0;
    vc.tailLeft = 0;
    vc.stage = 0;
    vc.note = -1;
    vc.vel = 0.0;
}

void FluteModule::reset() {
    for (auto& vc : voices_) clearVoice(vc);
    triggerCounter_ = 0;
    bendSemis_ = 0.0;
    seedFilter();
}

double FluteModule::noiseWhite(Voice& vc) {
    uint32_t s = vc.rng;
    if (s == 0) s = 22222u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    vc.rng = s;
    return static_cast<double>(s >> 8) / 8388608.0 - 1.0;  // ~[-1, 1]
}

double FluteModule::svfBandpass(double& low, double& band, double input, double fCoeff, double damp) {
    low += fCoeff * band;
    const double high = input - low - damp * band;
    band += fCoeff * high;
    return band;
}

void FluteModule::triggerVoice(int v, int note, double vel) {
    Voice& vc = voices_[static_cast<size_t>(v)];
    const uint32_t seed = vc.rng ^ (static_cast<uint32_t>(note + 1) * 2654435761u);
    vc.rng = seed != 0 ? seed : 22222u;
    vc.note = note;
    vc.vel = std::clamp(vel, 0.05, 1.0);
    vc.stage = 1;
    vc.env = 0.0;
    vc.chiff = 1.0;
    vc.tailGain = 1.0;
    vc.tailLeft = 0;
    vc.age = ++triggerCounter_;
    vc.vibPhase = static_cast<double>(vc.rng % 6283u) * 0.001;
    vc.flowPhase = vc.vibPhase;
    vc.vibFade = 0.0;
    vc.boreLp = vc.boreLp2 = 0.0;
    vc.dcState = vc.dcState2 = 0.0;
    vc.svfLowA = vc.svfBandA = 0.0;
    vc.svfLowB = vc.svfBandB = 0.0;
    vc.sideHpState = 0.0;
    vc.sideCov = 0.0;
    vc.sideVar = 0.0;
    vc.boreWrite = 0;
    vc.bore2Write = 0;
    vc.apWrite = 0;
    vc.apL.fill(0.0f);
    vc.apR.fill(0.0f);
    // Pre-fill both bores with breath noise so the pipes speak from the
    // first post-trigger sample, instead of waiting a full period for
    // the first recirculation.
    for (int i = 0; i < kBoreSize; ++i)
        vc.bore[static_cast<size_t>(i)] = static_cast<float>(noiseWhite(vc) * 0.12 * vc.vel);
    for (int i = 0; i < kBoreSize; ++i)
        vc.bore2[static_cast<size_t>(i)] = static_cast<float>(noiseWhite(vc) * 0.08 * vc.vel);
}

void FluteModule::releaseVoice(Voice& vc) {
    if (vc.stage >= 1 && vc.stage <= 3) vc.stage = 4;
}

void FluteModule::tickVoice(Voice& vc, const TickParams& tp, double& outL, double& outR) {
    outL = 0.0;
    outR = 0.0;
    if (vc.stage == 0) return;

    // --- Breath-pressure ADSR (linear segments, per-sample rates) ---
    switch (vc.stage) {
        case 1:  // attack -> 1
            vc.env += tp.atkRate;
            if (vc.env >= 1.0) { vc.env = 1.0; vc.stage = 2; }
            break;
        case 2:  // decay -> sustain
            vc.env -= tp.decRate;
            if (vc.env <= tp.susLvl) { vc.env = tp.susLvl; vc.stage = 3; }
            break;
        case 3:  // sustain
            break;
        case 4:  // release -> 0, then short ring-out tail
            vc.env -= tp.relRate;
            if (vc.env <= 0.0) {
                vc.env = 0.0;
                vc.stage = 5;
                vc.tailLeft = static_cast<int>(tp.tailSamples);
                vc.tailGain = 1.0;
            }
            break;
        case 5:  // tail: linear output fade while the bore rings down
            --vc.tailLeft;
            vc.tailGain = tp.tailSamples > 0.0
                              ? std::max(0.0, static_cast<double>(vc.tailLeft) / tp.tailSamples)
                              : 0.0;
            if (vc.tailLeft <= 0) {
                clearVoice(vc);
                return;
            }
            break;
    }

    // --- Pitch + vibrato (pitch depth and pressure AM, ~80 ms fade-in) ---
    vc.vibFade = std::min(1.0, vc.vibFade + 1.0 / (0.08 * sr_));
    vc.vibPhase += 2.0 * kPi * tp.vibRate / sr_;
    if (vc.vibPhase > 2.0 * kPi) vc.vibPhase -= 2.0 * kPi;
    const double vibSin = std::sin(vc.vibPhase);
    const double vibAmtEff = tp.vibAmt * vc.vibFade;
    const double vibMult = std::pow(2.0, vibSin * vibAmtEff * 60.0 / 1200.0);  // +/-60 cents max
    double freq = midiHz(vc.note) * tp.bendMult * tp.octaveMult * vibMult;
    freq = std::clamp(freq, 4.0, 0.45 * sr_);
    const double period = std::clamp(sr_ / freq, 8.0, 11000.0);

    // Phase compensation per pipe: in-loop LP lag + DC-blocker lead,
    // exact discrete one-pole phases. L = (2*pi + phi_filters)/w.
    auto pipeLen = [&](double fHz) {
        const double w = 2.0 * kPi * fHz / sr_;
        const double sw = std::sin(w), cw = std::cos(w);
        const double phiLp = -std::atan2((1.0 - tp.lpCoeff) * sw, 1.0 - (1.0 - tp.lpCoeff) * cw);
        const double phiHp = std::atan2(sw, 1.0 - cw) -
                             std::atan2((1.0 - tp.dcCoeff) * sw, 1.0 - (1.0 - tp.dcCoeff) * cw);
        const double per = std::clamp(sr_ / fHz, 8.0, 11000.0);
        return std::clamp(per + (w > 1e-9 ? (phiHp + phiLp) / w : 0.0), 2.0, 8000.0);
    };
    const double boreLen = pipeLen(freq);
    const double boreLen2 = pipeLen(std::min(2.0 * freq, 0.45 * sr_));

    // --- PIPE reads: absorption LP + ~20 Hz DC blocker per pipe ---
    const double raw1 = readCubic<kBoreSize>(vc.bore, vc.boreWrite, boreLen);
    const double raw2 = readCubic<kBoreSize>(vc.bore2, vc.bore2Write, boreLen2);
    vc.boreLp += tp.lpCoeff * (raw1 - vc.boreLp);
    vc.boreLp2 += tp.lpCoeff * (raw2 - vc.boreLp2);
    vc.dcState += tp.dcCoeff * (vc.boreLp - vc.dcState);
    vc.dcState2 += tp.dcCoeff * (vc.boreLp2 - vc.dcState2);
    const double y1 = sanitize(vc.boreLp - vc.dcState);
    const double y2 = sanitize(vc.boreLp2 - vc.dcState2);

    // --- STEAM exciter: breath pressure (with vibrato AM) drives two
    // pitch-tracking SVF air bands + a subtle pure sine flow core. ---
    double pressure = std::clamp(vc.env * vc.vel * tp.breath, 0.0, 1.5);
    pressure *= 1.0 + 0.22 * vibAmtEff * vibSin;  // breath-pressure vibrato
    if (pressure < 0.0) pressure = 0.0;

    vc.flowPhase += freq / sr_;
    if (vc.flowPhase >= 1.0) vc.flowPhase -= 1.0;
    const double sineFlow = std::sin(2.0 * kPi * vc.flowPhase);

    const double white = noiseWhite(vc);
    const double noiseScale = pressure * (0.15 + 0.85 * tp.noiseAmt);
    // (a) Fundamental air band: living resonance at f0, Q 2.0..3.5 by STEAM.
    const double fA = std::clamp(2.0 * std::sin(kPi * std::clamp(freq, 60.0, 0.35 * sr_) / sr_), 0.001, 0.95);
    const double dampA = 1.0 / (2.0 + 1.5 * tp.steam);
    const double airA = svfBandpass(vc.svfLowA, vc.svfBandA, white * noiseScale, fA, dampA) * 1.6;
    // (b) Upper chiff band: fc = f0*(1.8+6*STEAM), lifted slightly by OVERBLOW.
    const double fcB = std::clamp(freq * (1.8 + 6.0 * tp.steam) * (1.0 + 0.5 * tp.overblow), 300.0, 0.35 * sr_);
    const double fB = std::clamp(2.0 * std::sin(kPi * fcB / sr_), 0.001, 0.95);
    const double airB = svfBandpass(vc.svfLowB, vc.svfBandB, white * noiseScale, fB, 1.0 / 1.1) * 1.0;

    vc.chiff *= tp.chiffDecay;
    const double chiffTerm = vc.chiff * white * (0.3 + 0.5 * tp.steam) * pressure * 1.2;
    const double exc = pressure * 0.12 * sineFlow + airA + airB + chiffTerm;

    // --- Dual independent pipes: own tanh feedback, no cross-coupling.
    // OVERBLOW crossfades steam injection + output fund -> 2nd harmonic. ---
    const double fb = std::clamp(0.78 + 0.20 * pressure, 0.70, 0.985);
    const double exc1 = exc * (1.0 - 0.5 * tp.overblow);
    // Pipe 2 is driven by the same steam plus its own 2nd-harmonic flow
    // component (the jet's harmonic pressure push when overblowing).
    const double sineFlow2 = std::sin(4.0 * kPi * vc.flowPhase);
    const double exc2 = exc * (0.25 + 0.75 * tp.overblow) + pressure * 0.20 * sineFlow2 * tp.overblow;
    const double boreIn1 = sanitize(std::tanh(y1 + exc1) * fb);
    const double boreIn2 = sanitize(std::tanh(y2 + exc2) * fb);
    vc.bore[static_cast<size_t>(vc.boreWrite)] = static_cast<float>(boreIn1);
    ++vc.boreWrite;
    if (vc.boreWrite >= kBoreSize) vc.boreWrite = 0;
    vc.bore2[static_cast<size_t>(vc.bore2Write)] = static_cast<float>(boreIn2);
    ++vc.bore2Write;
    if (vc.bore2Write >= kBoreSize) vc.bore2Write = 0;

    const double out1 = y1 + exc1 * 0.22;
    const double out2 = y2 + exc2 * 0.22;
    const double mono = out1 * (1.0 - tp.overblow) + out2 * tp.overblow;

    // --- DIFFUSER: symmetric Mid/Side air diffusion. Two mismatched
    // all-passes (opposite-sign g) on the mono signal; Side is the
    // decorrelated difference, high-passed ~300 Hz so lows stay centered.
    // outL = mono + width*sideHp, outR = mono - width*sideHp: zero Haas
    // shift, WIDTH==0 bit-identical mono. ---
    const double outGain = vc.stage == 5 ? vc.tailGain : 1.0;
    auto readIdx = [&](int len) {
        int ri = (vc.apWrite - len) % kDiffuserSize;
        if (ri < 0) ri += kDiffuserSize;
        return ri;
    };
    const double apOutL = allpassStep(vc.apL, readIdx(tp.diffuserLenL), vc.apWrite, mono, 0.5);
    const double apOutR = allpassStep(vc.apR, readIdx(tp.diffuserLenR), vc.apWrite, mono, -0.5);
    ++vc.apWrite;
    if (vc.apWrite >= kDiffuserSize) vc.apWrite = 0;
    const double side = (apOutR - apOutL) * 0.5;
    vc.sideHpState += tp.sideHpCoeff * (side - vc.sideHpState);
    const double sideHp = side - vc.sideHpState;
    // Orthogonalise Side against mono (running cov/var): for tonal pipe
    // signals the all-pass copies stay phase-correlated with mono, which
    // would tilt L/R RMS balance; subtracting the correlated component
    // keeps outL/outR energy matched at any width/pitch. WIDTH==0 still
    // yields bit-identical mono (side term multiplied by 0).
    vc.sideCov += tp.sideOrthoAlpha * (sideHp * mono - vc.sideCov);
    vc.sideVar += tp.sideOrthoAlpha * (mono * mono - vc.sideVar);
    const double sideOrtho = sideHp - (vc.sideVar > 1e-9 ? (vc.sideCov / vc.sideVar) * mono : 0.0);
    outL = (mono + tp.width * sideOrtho) * outGain;
    outR = (mono - tp.width * sideOrtho) * outGain;
}

void FluteModule::process(const MidiEvent* events, int n, const float*, const float*,
                          float* L, float* R, int frames) {
    if (!L || !R || frames <= 0) return;
    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);

    // Per-block control snapshot.
    TickParams tp;
    tp.breath = normToValue(specs_[0], norm_[0]);
    tp.steam = normToValue(specs_[1], norm_[1]);
    tp.noiseAmt = normToValue(specs_[2], norm_[2]);
    tp.overblow = normToValue(specs_[3], norm_[3]);
    tp.damping = normToValue(specs_[4], norm_[4]);
    tp.vibRate = normToValue(specs_[5], norm_[5]);
    tp.vibAmt = normToValue(specs_[6], norm_[6]);
    tp.width = normToValue(specs_[14], norm_[14]);
    tp.bendMult = std::pow(2.0, bendSemis_ / 12.0);
    tp.octaveMult = std::pow(2.0, static_cast<double>(std::lround(normToValue(specs_[7], norm_[7]))));
    const double atkSec = std::max(0.0002, normToValue(specs_[8], norm_[8]) / 1000.0);
    const double decSec = std::max(0.0005, normToValue(specs_[9], norm_[9]) / 1000.0);
    tp.susLvl = std::clamp(normToValue(specs_[10], norm_[10]) / 100.0, 0.0, 1.0);
    const double relSec = std::max(0.001, normToValue(specs_[11], norm_[11]) / 1000.0);
    tp.atkRate = 1.0 / (atkSec * sr_);
    tp.decRate = (1.0 - tp.susLvl) / (decSec * sr_);
    tp.relRate = 1.0 / (relSec * sr_);
    tp.lpCoeff = std::clamp(0.95 - tp.damping * 0.80, 0.15, 0.95);  // musical damping range
    tp.dcCoeff = 1.0 - std::exp(-2.0 * kPi * 20.0 / sr_);
    tp.chiffDecay = std::exp(-1.0 / (0.03 * sr_));
    tp.tailSamples = 0.18 * sr_;
    tp.sideHpCoeff = 1.0 - std::exp(-2.0 * kPi * 300.0 / sr_);
    tp.sideOrthoAlpha = 1.0 - std::exp(-1.0 / (0.25 * sr_));
    tp.diffuserLenL = std::clamp(static_cast<int>(0.0011 * sr_), 1, kDiffuserSize - 12);
    tp.diffuserLenR = std::clamp(static_cast<int>(0.0017 * sr_) | 1, 1, kDiffuserSize - 12);

    auto applyEvent = [&](const MidiEvent& ev) {
        if (ev.type == MidiEvent::NoteOn && ev.b > 0) {
            const int v = allocVoice(std::clamp(ev.a, 0, 127));
            triggerVoice(v, std::clamp(ev.a, 0, 127), static_cast<double>(ev.b) / 127.0);
        } else if (ev.type == MidiEvent::NoteOff || (ev.type == MidiEvent::NoteOn && ev.b == 0)) {
            for (auto& vc : voices_)
                if (vc.note == ev.a) releaseVoice(vc);
        } else if (ev.type == MidiEvent::PitchBend) {
            double pv = ev.value;
            if (pv == 0.0 && ev.b != 0) pv = (static_cast<double>(ev.b) - 8192.0) / 8192.0;
            bendSemis_ = std::clamp(pv * 2.0, -2.0, 2.0);
            tp.bendMult = std::pow(2.0, bendSemis_ / 12.0);
        }
    };

    int evIdx = 0;
    for (int i = 0; i < frames; ++i) {
        while (evIdx < n && events[evIdx].sampleOffset <= i) applyEvent(events[evIdx++]);
        double sumL = 0.0, sumR = 0.0;
        for (auto& vc : voices_) {
            if (vc.stage == 0) continue;
            double oL = 0.0, oR = 0.0;
            tickVoice(vc, tp, oL, oR);
            if (!std::isfinite(oL) || !std::isfinite(oR)) {
                clearVoice(vc);
                continue;
            }
            sumL += oL;
            sumR += oR;
        }
        L[i] = static_cast<float>(sanitize(sumL));
        R[i] = static_cast<float>(sanitize(sumR));
    }
    while (evIdx < n) applyEvent(events[evIdx++]);

    // Page B CUTOFF/RESO: stereo Biquad LPF, updated per sample with ~18 ms
    // one-pole smoothing (unified melodic filter parity; never hard-bypassed).
    const double vol = normToValue(specs_[15], norm_[15]);
    const double volGain = vol <= -59.9 ? 0.0 : std::pow(10.0, vol / 20.0);
    const double cutoffHz = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    const double reso = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
    const double kSmooth = 1.0 - std::exp(-(1.0 / sr_) / 0.018);
    for (int i = 0; i < frames; ++i) {
        cutSmooth_ += (cutoffHz - cutSmooth_) * kSmooth;
        resSmooth_ += (reso - resSmooth_) * kSmooth;
        lpfL_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
        lpfR_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
        L[i] = lpfL_.process(static_cast<float>(L[i] * volGain));
        R[i] = lpfR_.process(static_cast<float>(R[i] * volGain));
    }
}

}  // namespace expander
