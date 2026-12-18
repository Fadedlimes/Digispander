#include "SublabModule.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

constexpr double kTwoPi = 6.28318530717958647693;
constexpr double kDenormCutoff = 1e-18;

inline double smoothCoeff(double timeSec, double sr) {
    if (timeSec <= 0.0) return 1.0;
    return 1.0 - std::exp(-1.0 / (timeSec * sr));
}

inline double dguard(double x) {
    return (std::fabs(x) < kDenormCutoff) ? 0.0 : x;
}

// ---------------------------------------------------------------------------
// Core morphable oscillator
//   shape 0.0 = sine, 0.33 = triangle, 0.66 = rounded bass saw, 1.0 = hollow pulse
// ---------------------------------------------------------------------------
double SublabModule::coreWave(double p, double shape) {
    p = dguard(std::fmod(p, 1.0));
    if (p < 0.0) p += 1.0;
    const double sine = std::sin(kTwoPi * p);
    const double tri = 1.0 - 4.0 * std::fabs(p - 0.5);
    const double saw = 2.0 * p - 1.0;
    const double roundedSaw = saw * 0.9;
    const double sq = (p < 0.5) ? 1.0 : -1.0;

    const double segF = std::clamp(shape * 3.0, 0.0, 2.999999);
    const int seg = static_cast<int>(std::floor(segF));
    const double frac = segF - static_cast<double>(seg);

    double a = sine, b = tri;
    if (seg == 1) { a = tri; b = roundedSaw; }
    else if (seg == 2) { a = roundedSaw; b = sq; }
    return dguard(a * (1.0 - frac) + b * frac);
}

// ---------------------------------------------------------------------------
// Bounded West-Coast wavefolder (3 reflection passes max)
// ---------------------------------------------------------------------------
double SublabModule::wavefold(double x, double fold) {
    // Smooth sinusoidal Buchla-style West-Coast folder.
    // Constant-RMS harmonic growth across fold in [0,1], no hard-clipping
    // jumps or abrupt phase-flip spikes. std::sin(x * drive * pi/2) already
    // holds ~0.707 RMS, so no extra normalization is applied.
    const double drive = 1.0 + fold * 4.5;
    const double a = drive * 1.5707963267948966; // * pi/2
    const double folded = std::sin(x * a);
    const double wet = std::clamp(fold / 0.15, 0.0, 1.0);
    return dguard(x * (1.0 - wet) + folded * wet);
}

// ---------------------------------------------------------------------------
// Asymmetric tube/tanh saturation
// ---------------------------------------------------------------------------
double SublabModule::tubeDrive(double x, double drive) {
    if (drive <= 0.0) return dguard(x);
    const double posGain = 1.0 + drive * 0.6;
    const double negGain = 1.0 + drive * 0.4;
    double y = (x >= 0.0) ? std::tanh(x * posGain) : -std::tanh(-x * negGain);
    return dguard(std::tanh(y * (1.0 - drive * 0.25)));
}

// ---------------------------------------------------------------------------
double SublabModule::noteHz(int note, double octave) {
    const double f = 440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0 +
                                        octave);
    return std::clamp(f, 20.0, 0.42 * sr_);
}

// ---------------------------------------------------------------------------
SublabModule::SublabModule() {
    specs_[0]  = {"SUB LVL",   16, 0.0,   1.0,    0.75,  false, WidgetHint::Level,   nullptr, 0};
    specs_[1]  = {"SHAPE",     17, 0.0,   1.0,    0.0,   false, WidgetHint::Waveform2,nullptr, 0};
    specs_[2]  = {"FOLD",      18, 0.0,   1.0,    0.0,   false, WidgetHint::Dial,     nullptr, 0};
    specs_[3]  = {"DRIVE",     19, 0.0,   1.0,    0.0,   false, WidgetHint::Drive,    nullptr, 0};
    specs_[4]  = {"PUNCH",     20, 0.0,   24.0,   7.0,   false, WidgetHint::Dial,     nullptr, 0};
    specs_[5]  = {"PUNCH T",   21, 2.0,   120.0,  18.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[6]  = {"GLIDE",     22, 0.0,   500.0,  0.0,   false, WidgetHint::Dial,     nullptr, 0};
    specs_[7]  = {"OCTAVE",    23, -2.0,  2.0,    0.0,   true,  WidgetHint::Bipolar,  nullptr, 0};
    specs_[8]  = {"ATK",       78, 0.5,   500.0,  2.5,   false, WidgetHint::Envelope, nullptr, 0};
    specs_[9]  = {"DEC",       79, 10.0,  3000.0, 320.0, false, WidgetHint::Envelope, nullptr, 0};
    specs_[10] = {"SUS",       80, 0.0,   100.0,  80.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[11] = {"REL",       81, 5.0,   2000.0, 65.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[12] = {"CUTOFF",    82, 40.0,  18000.0,2400.0,false, WidgetHint::Filter,   nullptr, 0};
    specs_[13] = {"RESO",      83, 0.5,   8.5,    1.2,   false, WidgetHint::Filter,   nullptr, 0};
    specs_[14] = {"WIDTH",     84, 0.0,   1.0,    0.25,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[15] = {"VOL",       85, -60.0, 0.0,    -3.0,  false, WidgetHint::Level,    nullptr, 0};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)],
                                                    specs_[static_cast<size_t>(i)].def);
}

void SublabModule::prepare(double sampleRate, int /*maxBlock*/) {
    sr_ = sampleRate;
    invSr_ = 1.0 / sr_;
    lpfL_.reset(); lpfR_.reset();
    hpfUpper1_.reset(); hpfUpper2_.reset();
    lpfWidth1_.reset(); lpfWidth2_.reset();
    hpfWidth1_.reset(); hpfWidth2_.reset();
    dcL_.reset(); dcR_.reset();
    apWidthLow_.reset(); apWidthM_.reset(); apWidthS_.reset();
    sHiDelay_ = 0.0;
    heldNotes_.fill(-1);
    heldCount_ = 0;
    // Mono 4th-order upper HPF (~85 Hz) separating upper from sub.
    // Keeps C1 sub (~32.7 Hz) attenuated ~33 dB to prevent phase cancellation
    // while letting low-bass 2x/3x/4x harmonics bloom without a brickwall.
    hpfUpper1_.setHighpass(sr_, 85.0, 0.707);
    hpfUpper2_.setHighpass(sr_, 85.0, 0.707);
    // LR4 250 Hz crossover on mono total (4 distinct Biquads, Q=0.70710678)
    lpfWidth1_.setLowpass(sr_, 250.0, 0.70710678);
    lpfWidth2_.setLowpass(sr_, 250.0, 0.70710678);
    hpfWidth1_.setHighpass(sr_, 250.0, 0.70710678);
    hpfWidth2_.setHighpass(sr_, 250.0, 0.70710678);
    // Niemitalo 90 deg quadrature allpass pair coefficients (a = coeff^2)
    // a_m on low & high (m path, no delay), a_s on high (s path, +1 sample delay)
    apWidthM_.s[0].a = 0.1617584983677;
    apWidthM_.s[1].a = 0.7330289323414;
    apWidthM_.s[2].a = 0.9453497003291;
    apWidthM_.s[3].a = 0.9905991566845;
    apWidthLow_ = apWidthM_;     // same a_m coefficients on low
    apWidthS_.s[0].a = 0.4794008655888;
    apWidthS_.s[1].a = 0.8762184935393;
    apWidthS_.s[2].a = 0.9765975895081;
    apWidthS_.s[3].a = 0.9974992559355;
    v_ = Voice{};
    lastFiniteL_ = 0.0;
    lastFiniteR_ = 0.0;
}

void SublabModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    const ParamSpec& ps = specs_[static_cast<size_t>(index)];
    switch (index) {
        case 0: p_.subLvl   = normToValue(ps, norm_[0]); break;
        case 1: p_.shape    = normToValue(ps, norm_[1]); break;
        case 2: p_.fold     = normToValue(ps, norm_[2]); break;
        case 3: p_.drive    = normToValue(ps, norm_[3]); break;
        case 4: p_.punchSemi= normToValue(ps, norm_[4]); break;
        case 5: p_.punchTms = normToValue(ps, norm_[5]); break;
        case 6: p_.glideMs  = normToValue(ps, norm_[6]); break;
        case 7: p_.octave   = normToValue(ps, norm_[7]); break;
        case 8: p_.atkMs    = normToValue(ps, norm_[8]); break;
        case 9: p_.decMs    = normToValue(ps, norm_[9]); break;
        case 10:p_.susPct   = normToValue(ps, norm_[10]); break;
        case 11:p_.relMs    = normToValue(ps, norm_[11]); break;
        case 12:p_.cutoffHz = normToValue(ps, norm_[12]); break;
        case 13:p_.reso     = normToValue(ps, norm_[13]); break;
        case 14:p_.width    = normToValue(ps, norm_[14]); break;
        case 15:p_.volDB    = normToValue(ps, norm_[15]); break;
    }
    if (index == 12 || index == 13) {
        const double q = std::clamp(p_.reso, 0.5, 8.5);
        lpfL_.setLowpass(sr_, p_.cutoffHz, q);
        lpfR_.setLowpass(sr_, p_.cutoffHz, q);
    }
}

void SublabModule::reset() {
    lpfL_.reset(); lpfR_.reset();
    hpfUpper1_.reset(); hpfUpper2_.reset();
    lpfWidth1_.reset(); lpfWidth2_.reset();
    hpfWidth1_.reset(); hpfWidth2_.reset();
    dcL_.reset(); dcR_.reset();
    apWidthLow_.reset(); apWidthM_.reset(); apWidthS_.reset();
    sHiDelay_ = 0.0;
    heldNotes_.fill(-1);
    heldCount_ = 0;
    v_ = Voice{};
    lastFiniteL_ = 0.0;
    lastFiniteR_ = 0.0;
}

void SublabModule::startNote(int note, double vel, bool legato) {
    const double f = noteHz(note, p_.octave);
    const bool wasHeld = legato; // heldCount_ > 0 BEFORE adding this note

    // Add note to heldNotes_ (dedup; drop oldest if full).
    bool alreadyHeld = false;
    for (int i = 0; i < heldCount_; ++i) {
        if (heldNotes_[static_cast<size_t>(i)] == note) { alreadyHeld = true; break; }
    }
    if (!alreadyHeld) {
        if (heldCount_ >= 16) {
            for (int i = 0; i < 15; ++i) heldNotes_[static_cast<size_t>(i)] = heldNotes_[static_cast<size_t>(i + 1)];
            heldNotes_[15] = note;
        } else {
            heldNotes_[static_cast<size_t>(heldCount_++)] = note;
        }
    }

    if (!wasHeld) {
        // Fresh hit (even if previous note was in Release).
        v_.envStage = 1;
        v_.punchEnv = 1.0;
        v_.pitch = f;
        v_.targetPitch = f;
        if (!v_.active || v_.env < 0.02) {
            v_.phase = 0.0;
            v_.subOctPhase = 0.0;
            v_.env = 0.0;
        }
    } else {
        // Overlapping key (true legato / step overlap).
        if (p_.glideMs > 1.0) {
            v_.targetPitch = f;
            if (v_.envStage == 4 || v_.envStage == 0) v_.envStage = 1;
        } else {
            v_.pitch = f;
            v_.targetPitch = f;
            v_.envStage = 1;
            v_.punchEnv = 1.0;
        }
    }
    v_.targetNote = note;
    v_.note = note;
    v_.vel = std::clamp(vel, 0.05, 1.0);
    v_.velGain = 0.20 + 0.80 * v_.vel;
    v_.active = true;
}

void SublabModule::releaseNote() {
    if (v_.active && v_.envStage < 4) v_.envStage = 4;
}

void SublabModule::glidePitch() {
    if (!v_.active) return;
    const double glideSec = p_.glideMs / 1000.0;
    if (glideSec <= 0.0) {
        v_.pitch = v_.targetPitch;
    } else {
        const double c = smoothCoeff(glideSec, sr_);
        v_.pitch += (v_.targetPitch - v_.pitch) * c;
        v_.pitch = dguard(v_.pitch);
    }
}

void SublabModule::advancePhase() {
    if (!v_.active) return;
    // Punch pitch-drop applied to the fundamental phase rate.
    double pitch = v_.pitch;
    if (v_.punchEnv > 0.0) {
        pitch *= std::pow(2.0, (p_.punchSemi / 12.0) * v_.punchEnv);
    }
    const double dt = pitch * invSr_;
    v_.phase += dt;
    if (v_.phase >= 1.0) v_.phase -= 1.0;
    const double subOctFreq = pitch * 0.5;
    v_.subOctPhase += subOctFreq * invSr_;
    if (v_.subOctPhase >= 1.0) v_.subOctPhase -= 1.0;
}

void SublabModule::envTick() {
    if (!v_.active) return;
    switch (v_.envStage) {
        case 1: {
            const double c = smoothCoeff(std::max(0.0005, p_.atkMs / 1000.0), sr_);
            v_.env += (1.0 - v_.env) * c;
            if (v_.env >= 0.998) { v_.env = 1.0; v_.envStage = 2; }
            break;
        }
        case 2: {
            const double sus = std::clamp(p_.susPct / 100.0, 0.0, 1.0);
            const double c = smoothCoeff(std::max(0.005, p_.decMs / 1000.0), sr_);
            v_.env += (sus - v_.env) * c;
            if (std::fabs(v_.env - sus) < 0.002) { v_.env = sus; v_.envStage = 3; }
            break;
        }
        case 3:
            v_.env = std::clamp(p_.susPct / 100.0, 0.0, 1.0);
            break;
        case 4: {
            const double c = smoothCoeff(std::max(0.005, p_.relMs / 1000.0), sr_);
            v_.env += (0.0 - v_.env) * c;
            if (v_.env < 0.001) { v_.env = 0.0; v_.envStage = 0; v_.active = false; }
            break;
        }
        default: break;
    }
    if (v_.punchEnv > 0.0) {
        const double c = smoothCoeff(std::max(0.002, p_.punchTms / 1000.0), sr_);
        v_.punchEnv -= c * v_.punchEnv;
        if (v_.punchEnv < 0.001) v_.punchEnv = 0.0;
    }
    v_.env = dguard(v_.env);
}

double SublabModule::renderSub() {
    if (!v_.active) return 0.0;
    // Gentle -1 octave sub-harmonic (<=25%), rolled off below 28 Hz sub-octave freq
    const double subOctFreq = v_.pitch * 0.5;
    double subOctMix = 0.0;
    if (subOctFreq >= 28.0) {
        const double t = std::clamp((subOctFreq - 28.0) / (56.0 - 28.0), 0.0, 1.0);
        subOctMix = 0.25 * t;
    }
    double subFund = std::sin(kTwoPi * v_.phase);
    double subOct = std::sin(kTwoPi * v_.subOctPhase);
    double sub = subFund + subOctMix * subOct;

    const double resoBoost = 1.0 + std::max(0.0, p_.reso - 1.2) * 0.08;
    return dguard(sub * p_.subLvl * v_.env * v_.velGain * resoBoost);
}

void SublabModule::renderUpper(double sub, double& outL, double& outR) {
    outL = 0.0;
    outR = 0.0;
    if (!v_.active) return;

    double sig = coreWave(v_.phase, p_.shape);
    sig = wavefold(sig, p_.fold);
    sig = tubeDrive(sig, p_.drive);
    sig = dcL_.process(sig);
    sig = dguard(sig);
    sig *= v_.env * v_.velGain;

    // Mono upper: 4th-order HPF + resonant LPF (CUTOFF/RESO)
    double upMono = lpfL_.process(hpfUpper2_.process(hpfUpper1_.process(sig)));

    // Weight upper relative to sub before summing (~0.475 keeps the upper
    // harmonics present but sub-dominant at default SHAPE/FOLD).
    upMono *= 0.475;

    // Fold-relative gain on upper + sub-headroom compensation:
    //   - sin wrapper softens the wave at low drive (dip near fold=0.2)
    //   - adds harmonics at high drive (climb near fold=1.0)
    // Compensate so RMS stays flat across the FOLD sweep.
    double total = sub + upMono;
    if (p_.fold > 0.0) {
        const double drive = 1.0 + p_.fold * 4.5;
        const double foldGain = 1.4 - 0.8 * drive / 5.5;
        upMono *= foldGain;
        const double wet = std::clamp(p_.fold / 0.15, 0.0, 1.0);
        total = sub * (1.0 - 0.12 * wet * drive / 5.5) + upMono;
    }

    // Overall trim for lineup parity with tb303/vapoly/fm (-14 to -10 dBFS
    // peak at vel=100), with a gentle tanh soft ceiling above ~0.95 to prevent
    // harsh digital clipping at VOL=0 dB with FOLD/DRIVE/RESO cranked.
    total *= 0.34;
    if (std::fabs(total) > 0.95) total = 0.95 * std::tanh(total / 0.95);

    // LR4 250 Hz crossover on mono total (4 distinct Biquads)
    const double low = lpfWidth2_.process(lpfWidth1_.process(total));
    const double high = hpfWidth2_.process(hpfWidth1_.process(total));

    const double w = std::clamp(p_.width, 0.0, 1.0);
    const double norm = 1.0 / std::sqrt(1.0 + w * w);
    if (w > 0.0) {
        // Hilbert pair with LR4 phase alignment:
        //   lowI = a_m chain on low (mono, added to both channels)
        //   mHi  = a_m chain on high (no delay)
        //   sHi  = a_s chain on high with 1-sample input delay
        const double lowI = apWidthLow_.process(low);
        const double mHi = apWidthM_.process(high);
        const double sIn = sHiDelay_;
        sHiDelay_ = high;
        const double sHi = apWidthS_.process(sIn);
        outL = dguard(lowI + (mHi + w * sHi) * norm);
        outR = dguard(lowI + (mHi - w * sHi) * norm);
    } else {
        outL = dguard(total);
        outR = dguard(total);
    }
    outL = dguard(outL);
    outR = dguard(outR);
}

void SublabModule::process(const MidiEvent* events, int n, const float*, const float*,
                           float* L, float* R, int frames) {
    MidiEvent ev[128];
    int nn = std::min(n, 128);
    for (int k = 0; k < nn; ++k) ev[k] = events[k];
    for (int a = 1; a < nn; ++a) {
        const MidiEvent key = ev[a];
        int b = a - 1;
        while (b >= 0 && ev[b].sampleOffset > key.sampleOffset) {
            ev[b + 1] = ev[b];
            --b;
        }
        ev[b + 1] = key;
    }

    const double volGain = (p_.volDB <= -59.9) ? 0.0 : std::pow(10.0, p_.volDB / 20.0);

    int pos = 0;
    int ei = 0;
    while (pos < frames) {
        int off = (ei < nn) ? ev[ei].sampleOffset : frames;
        if (off < 0) off = 0;
        if (off > frames) off = frames;

        for (int i = pos; i < off; ++i) {
            glidePitch();
            envTick();
            advancePhase();

            const double sub = renderSub();
            double upL = 0.0, upR = 0.0;
            renderUpper(sub, upL, upR);

            double outL = upL;
            double outR = upR;

            outL = dguard(outL * volGain);
            outR = dguard(outR * volGain);
            if (!std::isfinite(outL)) outL = lastFiniteL_;
            if (!std::isfinite(outR)) outR = lastFiniteR_;
            lastFiniteL_ = outL;
            lastFiniteR_ = outR;

            L[static_cast<size_t>(i)] = static_cast<float>(outL);
            R[static_cast<size_t>(i)] = static_cast<float>(outR);
        }

        // Apply all events at sample offset `off` (before rendering sample `off`).
        if (off < frames) {
            while (ei < nn && ev[ei].sampleOffset == off) {
                const MidiEvent& e = ev[ei];
                if (e.type == MidiEvent::NoteOn && e.b > 0) {
                    const bool wasHeld = (heldCount_ > 0);
                    startNote(e.a, static_cast<double>(e.b) / 127.0, wasHeld);
                } else if (e.type == MidiEvent::NoteOff ||
                           (e.type == MidiEvent::NoteOn && e.b == 0)) {
                    // Remove note from heldNotes_ if present.
                    int removeIdx = -1;
                    for (int i = 0; i < heldCount_; ++i) {
                        if (heldNotes_[static_cast<size_t>(i)] == e.a) { removeIdx = i; break; }
                    }
                    if (removeIdx >= 0) {
                        for (int i = removeIdx; i < heldCount_ - 1; ++i)
                            heldNotes_[static_cast<size_t>(i)] = heldNotes_[static_cast<size_t>(i + 1)];
                        heldCount_--;
                    }
                    if (heldCount_ > 0) {
                        // Last-note priority mono: switch to most recently held note.
                        v_.note = heldNotes_[static_cast<size_t>(heldCount_ - 1)];
                        v_.targetPitch = noteHz(v_.note, p_.octave);
                        // Do NOT release - the held note continues.
                    } else {
                        releaseNote();
                    }
                }
                ++ei;
            }
        }
        pos = off;
    }
}
}  // namespace expander
