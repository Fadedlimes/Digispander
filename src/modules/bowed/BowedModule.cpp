#include "BowedModule.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ParameterMap.h"

namespace expander {

namespace {
constexpr double kPi = 3.14159265358979323846;
// Wooden body modes: Helmholtz air (~190 Hz), main wood plate (~430 Hz),
// upper chest resonance (~880 Hz), bridge wood sheen (~2100 Hz).
constexpr double kBodyFreq[4] = {190.0, 430.0, 880.0, 2100.0};
constexpr double kBodyGain[4] = {0.85, 1.0, 0.55, 0.35};
constexpr double kBodyDamp[4] = {0.35, 0.55, 0.75, 1.1};  // 1/Q per band
// Per-voice vibrato rate factors (+/-8% ensemble spread around 5.2 Hz).
constexpr double kVibRateFactor[8] = {0.92, 0.96, 1.0, 1.04, 1.08, 0.97, 1.03, 0.94};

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

// Freeverb-style all-pass step on a fixed ring (DIFFUSER): out = -x + bufout;
// buf = x + bufout*g. Indices handled by caller.
double allpassStep(std::array<float, 512>& buf, int readIdx, int writeIdx, double x, double g) {
    const double bufout = buf[static_cast<size_t>(readIdx)];
    const double out = -x + bufout;
    buf[static_cast<size_t>(writeIdx)] = static_cast<float>(x + bufout * g);
    return out;
}

double sanitize(double x) { return std::isfinite(x) ? std::clamp(x, -4.0, 4.0) : 0.0; }
}  // namespace

BowedModule::BowedModule() {
    specs_[0] = {"BOW VEL",  16, 0.0,   1.0,    0.70,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[1] = {"PRESSURE", 17, 0.0,   1.0,    0.55,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[2] = {"BOW POS",  18, 0.05,  0.50,   0.16,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[3] = {"ROSIN",    19, 0.0,   1.0,    0.25,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[4] = {"BODY",     20, 0.0,   1.0,    0.55,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[5] = {"DAMPING",  21, 0.0,   1.0,    0.35,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[6] = {"VIB AMT",  22, 0.0,   1.0,    0.18,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[7] = {"OCTAVE",   23, -2.0,  2.0,    0.0,   true,  WidgetHint::Bipolar,  nullptr, 0};
    specs_[8]  = {"ATK",    78, 2.0,   800.0,  55.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[9]  = {"DEC",    79, 5.0,   2000.0, 300.0, false, WidgetHint::Envelope, nullptr, 0};
    specs_[10] = {"SUS",    80, 0.0,   100.0,  85.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[11] = {"REL",    81, 10.0,  3000.0, 320.0, false, WidgetHint::Envelope, nullptr, 0};
    specs_[12] = {"CUTOFF", 82, 20.0,  18000.0, 18000.0, false, WidgetHint::Filter, nullptr, 0};
    specs_[13] = {"RESO",   83, 0.5,   8.5,    0.707, false, WidgetHint::Filter,   nullptr, 0};
    specs_[14] = {"WIDTH",  84, 0.0,   1.0,    0.35,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[15] = {"VOL",    85, -60.0, 0.0,    0.0,   false, WidgetHint::Level,    nullptr, 0};
    for (int i = 0; i < 16; ++i) norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
}

void BowedModule::seedFilter() {
    cutSmooth_ = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resSmooth_ = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
    lpfL_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
    lpfR_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
    lpfL_.reset();
    lpfR_.reset();
}

void BowedModule::prepare(double sampleRate, int) {
    sr_ = sampleRate;
    reset();
}

void BowedModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
}

int BowedModule::allocVoice(int note) {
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

void BowedModule::clearVoice(Voice& vc) {
    vc.tail.fill(0.0f);
    vc.tailWrite = 0;
    vc.tailLp = 0.0;
    vc.dcState = 0.0;
    vc.env = 0.0;
    vc.tailGain = 1.0;
    vc.tailLeft = 0;
    vc.stage = 0;
    vc.note = -1;
    vc.vel = 0.0;
    vc.phase = 0.0;
    vc.prevOut = 0.0;
    vc.vibPhase = 0.0;
    vc.vibFade = 0.0;
    vc.bite = 0.0;
    vc.rosinLp = 0.0;
    vc.rosinBp = 0.0;
}

void BowedModule::reset() {
    for (auto& vc : voices_) clearVoice(vc);
    triggerCounter_ = 0;
    bendSemis_ = 0.0;
    seedFilter();
}

double BowedModule::noiseWhite(Voice& vc) {
    uint32_t s = vc.rng;
    if (s == 0) s = 22222u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    vc.rng = s;
    return static_cast<double>(s >> 8) / 8388608.0 - 1.0;  // ~[-1, 1]
}

double BowedModule::svfBandpass(double& low, double& band, double input, double fCoeff, double damp) {
    low += fCoeff * band;
    const double high = input - low - damp * band;
    band += fCoeff * high;
    return band;
}

// PolyBLEP saw: 2*p - 1 - polyblep(p, dt)
// pressure: 0=flautando (sin blend) .. 0.7=classic .. 1=over-pressure (tanh edge)
double BowedModule::helmholtzSaw(double p, double dt, double pressure) {
    const double saw = 2.0 * p - 1.0;
    // PolyBLEP at rising edge (p wraps from ~1 to 0)
    const double blep = (p < dt) ? (p / dt) + (p / dt) - (p / dt) * (p / dt) - 1.0 : 0.0;
    const double sawBlep = saw - blep;
    // Pressure shaping: low->sin, mid->saw, high->tanh edge
    if (pressure <= 0.33) {
        const double t = pressure / 0.33;
        const double sinWave = std::sin(2.0 * kPi * p);
        return sinWave * (1.0 - t) + sawBlep * t;
    } else if (pressure <= 0.67) {
        const double t = (pressure - 0.33) / 0.34;
        return sawBlep * (1.0 - t) + sawBlep * t;  // classic saw at 0.5
    } else {
        const double t = (pressure - 0.67) / 0.33;
        // Over-pressure: tanh saturation on the edge
        const double driven = std::tanh(1.8 * (sawBlep + 0.15));
        return sawBlep * (1.0 - t) + driven * t;
    }
}

// Bow-position comb: s(p) - s(p - bowPos), normalized by 1/(0.35 + sin(pi*bowPos))
// At bowPos=0.06 (ponticello): bright upper harmonics
// At bowPos=0.16 (normale): balanced (suppresses 6th/7th harmonic)
// At bowPos=0.48 (sul tasto): hollow, woody, flute-like mellow tone
double BowedModule::bowPositionComb(double p, double dt, double pressure, double bowPos) {
    const double shifted = p - bowPos;
    const double p2 = shifted - std::floor(shifted);
    const double s1 = helmholtzSaw(p, dt, pressure);
    const double s2 = helmholtzSaw(p2, dt, pressure);
    // Normalization keeps level steady across 0.05..0.50
    const double norm = 1.0 / (0.35 + std::sin(kPi * bowPos));
    return (s1 - s2) * norm;
}

void BowedModule::triggerVoice(int v, int note, double vel) {
    Voice& vc = voices_[static_cast<size_t>(v)];
    const uint32_t seed = vc.rng ^ (static_cast<uint32_t>(note + 1) * 2654435761u);
    vc.rng = seed != 0 ? seed : 22222u;
    vc.note = note;
    vc.vel = std::clamp(vel, 0.05, 1.0);
    vc.stage = 1;
    vc.env = 0.0;
    vc.tailGain = 1.0;
    vc.tailLeft = 0;
    vc.age = ++triggerCounter_;
    vc.vibPhase = static_cast<double>(vc.rng % 6283u) * 0.001;
    vc.vibFade = 0.0;
    vc.bite = 1.0;
    vc.prevOut = 0.0;
    vc.rosinLp = 0.0;
    vc.rosinBp = 0.0;
    // NO pre-fill of delay buffer (Helmholtz speaks instantly from sample 0)
}

void BowedModule::releaseVoice(Voice& vc) {
    if (vc.stage >= 1 && vc.stage <= 3) vc.stage = 4;
}

void BowedModule::tickVoice(Voice& vc, const TickParams& tp, int voiceIdx, double& monoOut) {
    monoOut = 0.0;
    if (vc.stage == 0) return;

    // --- Bow-arm ADSR (linear segments, per-sample rates) ---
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
        case 5:  // tail: linear output fade while the string rings down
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

    // --- Pitch & vibrato ---
    vc.vibFade = std::min(1.0, vc.vibFade + 1.0 / (0.08 * sr_));
    const double vibRate = 5.2 * kVibRateFactor[voiceIdx & 7];
    vc.vibPhase += 2.0 * kPi * vibRate / sr_;
    if (vc.vibPhase > 2.0 * kPi) vc.vibPhase -= 2.0 * kPi;
    const double vibMult = std::pow(2.0, std::sin(vc.vibPhase) * tp.vibAmt * vc.vibFade * 45.0 / 1200.0);
    double freq = midiHz(vc.note) * tp.bendMult * tp.octaveMult * vibMult;
    freq = std::clamp(freq, 4.0, 0.42 * sr_);
    const double dt = freq / sr_;

    // Subtle slow bow-arm pressure tremor (~2.8 Hz)
    vc.vibPhase += 2.0 * kPi * 2.8 / sr_;
    if (vc.vibPhase > 2.0 * kPi) vc.vibPhase -= 2.0 * kPi;
    const double pressureTremor = 1.0 + 0.015 * tp.pressure * std::sin(vc.vibPhase * 0.54);

    // --- Helmholtz saw + bow-position comb ---
    vc.phase += dt;
    if (vc.phase >= 1.0) vc.phase -= 1.0;
    const double pressure = tp.pressure * pressureTremor;
    const double s = bowPositionComb(vc.phase, dt, pressure, tp.bowPos);

    // --- Rosin whisper (high-pass grit ~2.2 kHz) + short attack bite ---
    double rosinWhisper = 0.0;
    if (tp.rosin > 0.0) {
        // Simple 1-pole HPF at ~2.2 kHz for rosin "grit"
        static const double hp_coeff = 1.0 - std::exp(-2.0 * kPi * 2200.0 / 48000.0);
        static thread_local double hp_state = 0.0;
        const double white = noiseWhite(vc);
        hp_state += hp_coeff * (white - hp_state);
        const double hp_noise = white - hp_state;
        // Increase gain significantly to be audible in spectrum
        const double rosinNoise = hp_noise * (0.8 * vc.env * tp.rosin);
        // Short attack bite: ~25 ms transient
        vc.bite *= std::exp(-1.0 / (0.025 * sr_));
        const double biteNoise = vc.bite * noiseWhite(vc) * (0.18 * vc.env * tp.rosin);
        rosinWhisper = hp_noise * (0.8 * vc.env * tp.rosin) + biteNoise;
    }

    // --- Bow-arm velocity scaling ---
    const double bowEnv = vc.env * vc.vel * tp.bowVel;

    // --- Synthesized string output: bow-position comb * env + rosin ---
    double out = bowEnv * s + rosinWhisper;

    // --- Tuned delay tail (damped ring) ---
    // Read fractional
    const double tailLen = sr_ / std::max(freq, 20.0);
    const double tailRead = readCubic<kTailSize>(vc.tail, vc.tailWrite, tailLen);
    vc.tailLp += tp.tailLpCoeff * (tailRead - vc.tailLp);
    vc.dcState += tp.dcCoeff * (vc.tailLp - vc.dcState);
    const double tailFilt = vc.tailLp - vc.dcState;

    // Feed excitation into tail (light, 28%)
    const double tailIn = sanitize(vc.prevOut * 0.28 + out * 0.28);
    vc.tail[static_cast<size_t>(vc.tailWrite)] = static_cast<float>(tailIn);
    ++vc.tailWrite;
    if (vc.tailWrite >= kTailSize) vc.tailWrite = 0;

    // Tail feedback (DAMPING controls absorption; fb < 0.89 always)
    const double tailFb = std::clamp(tp.tailFb * (1.0 - tp.damping * 0.45), 0.55, 0.88);
    const double tailOut = tailFilt * tp.tailFb;

    // --- Mix: direct Helmholtz string + damped tail ---
    double mixed = sanitize(out + tailOut * 0.35);
    // Master output gain to keep levels reasonable
    mixed *= 0.35;

    // --- Bow-arm ADSR (linear segments, per-sample rates) ---
    switch (vc.stage) {
        case 1:
            vc.env += tp.atkRate;
            if (vc.env >= 1.0) { vc.env = 1.0; vc.stage = 2; }
            break;
        case 2:
            vc.env -= tp.decRate;
            if (vc.env <= tp.susLvl) { vc.env = tp.susLvl; vc.stage = 3; }
            break;
        case 3:
            break;
        case 4:
            vc.env -= tp.relRate;
            if (vc.env <= 0.0) {
                vc.env = 0.0;
                vc.stage = 5;
                vc.tailLeft = static_cast<int>(tp.tailSamples);
                vc.tailGain = 1.0;
            }
            break;
        case 5:
            --vc.tailLeft;
            vc.tailGain = tp.tailSamples > 0.0
                              ? std::max(0.0, static_cast<double>(vc.tailLeft) / tp.tailSamples)
                              : 0.0;
            if (vc.tailLeft <= 0) {
                clearVoice(vc);
                monoOut = 0.0;
                return;
            }
            break;
        default:
            break;
    }

    vc.prevOut = mixed;
    monoOut = mixed;
}

void BowedModule::process(const MidiEvent* events, int n, const float*, const float*,
                          float* L, float* R, int frames) {
    if (!L || !R || frames <= 0) return;
    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);

    // Per-block control snapshot.
    TickParams tp;
    tp.bowVel = normToValue(specs_[0], norm_[0]);
    tp.pressure = normToValue(specs_[1], norm_[1]);
    tp.bowPos = normToValue(specs_[2], norm_[2]);
    tp.rosin = normToValue(specs_[3], norm_[3]);
    tp.bodyAmt = normToValue(specs_[4], norm_[4]);
    tp.damping = normToValue(specs_[5], norm_[5]);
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
    // Tail feedback: 0.72 + 0.16*(1-damping), clamped 0.55..0.88
    tp.tailFb = std::clamp(0.72 + 0.16 * (1.0 - tp.damping), 0.55, 0.88);
    tp.tailLpCoeff = std::clamp(1.0 - tp.damping * 0.85, 0.15, 0.85);
    tp.dcCoeff = 1.0 - std::exp(-2.0 * kPi * 18.0 / sr_);
    tp.biteDecay = std::exp(-1.0 / (0.03 * sr_));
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
        }
    };

    // Body bank coefficients (constant per block).
    double bodyF[kBodyBands];
    for (int b = 0; b < kBodyBands; ++b)
        bodyF[b] = std::clamp(2.0 * std::sin(kPi * kBodyFreq[b] / sr_), 0.001, 0.5);

    int evIdx = 0;
    for (int i = 0; i < frames; ++i) {
        while (evIdx < n && events[evIdx].sampleOffset <= i) applyEvent(events[evIdx++]);
        double mono = 0.0;
        for (int vi = 0; vi < kVoices; ++vi) {
            Voice& vc = voices_[static_cast<size_t>(vi)];
            if (vc.stage == 0) continue;
            double m = 0.0;
            tickVoice(vc, tp, vi, m);
            if (!std::isfinite(m)) {
                clearVoice(vc);
                continue;
            }
            mono += m;
        }
        mono = sanitize(mono);

        // Wooden body: 4 parallel SVF bandpasses on summed signal,
        // blended by BODY with level normalization.
        double bodyOut = 0.0;
        const double bodyNorm = 1.35 / (kBodyGain[0] + kBodyGain[1] + kBodyGain[2] + kBodyGain[3]);
        for (int b = 0; b < kBodyBands; ++b) {
            const double band = svfBandpass(bodyLow_[static_cast<size_t>(b)], bodyBand_[static_cast<size_t>(b)],
                                            mono, bodyF[b], kBodyDamp[b]);
            bodyOut += band * kBodyGain[static_cast<size_t>(b)];
        }
        bodyOut *= bodyNorm;
        const double mixed = mono * (1.0 - 0.35 * tp.bodyAmt) + bodyOut * tp.bodyAmt;

        // Symmetric Mid/Side diffuser (orthogonalised side, zero Haas).
        auto readIdx = [&](int len) {
            int ri = (apWrite_ - len) % kDiffuserSize;
            if (ri < 0) ri += kDiffuserSize;
            return ri;
        };
        const double apOutL = allpassStep(apL_, readIdx(tp.diffuserLenL), apWrite_, mixed, 0.5);
        const double apOutR = allpassStep(apR_, readIdx(tp.diffuserLenR), apWrite_, mixed, -0.5);
        ++apWrite_;
        if (apWrite_ >= kDiffuserSize) apWrite_ = 0;
        const double side = (apOutR - apOutL) * 0.5;
        sideHpState_ += tp.sideHpCoeff * (side - sideHpState_);
        const double sideHp = side - sideHpState_;
        sideCov_ += tp.sideOrthoAlpha * (sideHp * mixed - sideCov_);
        sideVar_ += tp.sideOrthoAlpha * (mixed * mixed - sideVar_);
        const double sideOrtho = sideHp - (sideVar_ > 1e-9 ? (sideCov_ / sideVar_) * mixed : 0.0);
        L[i] = static_cast<float>(sanitize(mixed + tp.width * sideOrtho));
        R[i] = static_cast<float>(sanitize(mixed - tp.width * sideOrtho));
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
