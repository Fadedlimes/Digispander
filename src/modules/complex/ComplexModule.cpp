#include "ComplexModule.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"
#include "StereoWidener.h"

namespace expander {

namespace {

constexpr double kTwoPi = 2.0 * M_PI;
constexpr double kDcR = 0.995;       // DC blocker pole (~10 Hz @ 48 kHz)
constexpr double kVactrolStrikeTau = 0.004;   // 4 ms strike
constexpr double kVactrolDecayTau = 0.06;     // 60 ms decay
constexpr double kVactrolPluckTau = 0.015;    // 15 ms pluck decay
constexpr double kEnvMin = 0.0001;

static const char* kModeChoices[4] = {"LIN FM", "TZFM", "RM", "SYNC"};
static const char* kRatioChoices[10] = {"x0.5", "x1.0", "x1.5", "x2.0", "x3.0",
                                         "x4.0", "x5.0", "x6.0", "x7.0", "x8.0"};
static const char* kLpgChoices[4] = {"BOTH", "LPF", "VCA", "PLUCK"};

double midiHz(int note) { return 440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0); }

}  // namespace

// ============================================================================
// Oscillator waves (morph-based, bandlimited-enough for FM)
// ============================================================================

double ComplexModule::carrierWave(double phase, double wave) {
    // Sine -> Tri -> Saw, equal-RMS crossfade.
    const double s = std::sin(kTwoPi * phase);
    const double t = (phase < 0.5) ? (4.0 * phase - 1.0) : (3.0 - 4.0 * phase);
    const double saw = 2.0 * phase - 1.0;
    if (wave < 0.5) {
        const double th = wave * 2.0 * (M_PI / 2.0);  // 0..pi/2
        return s * std::cos(th) + t * std::sin(th);
    }
    const double th = (wave - 0.5) * 2.0 * (M_PI / 2.0);
    return t * std::cos(th) + saw * std::sin(th);
}

double ComplexModule::modWave(double phase, double wave) {
    // Sine -> Tri -> Saw -> Sqr, equal-RMS crossfade across 3 segments.
    const double s = std::sin(kTwoPi * phase);
    const double t = (phase < 0.5) ? (4.0 * phase - 1.0) : (3.0 - 4.0 * phase);
    const double saw = 2.0 * phase - 1.0;
    const double sqr = (phase < 0.5) ? 1.0 : -1.0;
    if (wave < 1.0 / 3.0) {
        const double th = wave * 3.0 * (M_PI / 2.0);
        return s * std::cos(th) + t * std::sin(th);
    }
    if (wave < 2.0 / 3.0) {
        const double th = (wave - 1.0 / 3.0) * 3.0 * (M_PI / 2.0);
        return t * std::cos(th) + saw * std::sin(th);
    }
    const double th = (wave - 2.0 / 3.0) * 3.0 * (M_PI / 2.0);
    return saw * std::cos(th) + sqr * std::sin(th);
}

// Buchla-style multi-stage sinusoidal wavefolder with RMS-balanced output.
double ComplexModule::wavefold(double x, double fold) {
    const double drive = 1.0 + fold * 14.0;   // more drive at high fold
    x *= drive;
    // Stage 1: reflect at +/-1
    if (x > 1.0) x = 2.0 - x;
    if (x < -1.0) x = -2.0 - x;
    // Stage 2: second reflection for richer harmonics
    if (x > 1.0) x = 2.0 - x;
    if (x < -1.0) x = -2.0 - x;
    // Soft ceiling
    x = std::tanh(x);
    // RMS compensation: louder at higher fold but never exceeds ~unity
    return x * (0.65 + 0.35 * (1.0 - fold * 0.5));
}

double ComplexModule::dcBlock(double x, double& x1, double& y1) {
    const double y = x - x1 + kDcR * y1;
    x1 = x;
    y1 = y;
    return y;
}

// ============================================================================
// Voice management
// ============================================================================

double ComplexModule::noteHz(int note) const {
    return midiHz(note) * std::pow(2.0, bendSemis_ / 12.0);
}

int ComplexModule::allocVoice() {
    // Prefer an idle voice; otherwise steal the quietest active one.
    int bestIdle = -1;
    double bestQuiet = 1e9;
    int bestQuietIdx = -1;
    for (int i = 0; i < kVoices; ++i) {
        Voice& v = voices_[static_cast<size_t>(i)];
        if (!v.active) { bestIdle = i; break; }
        if (v.env < bestQuiet) { bestQuiet = v.env; bestQuietIdx = i; }
    }
    if (bestIdle >= 0) return bestIdle;
    return bestQuietIdx;
}

void ComplexModule::startNote(int note, double vel) {
    const int slot = allocVoice();
    Voice& v = voices_[static_cast<size_t>(slot)];
    const bool wasIdle = !v.active;
    const double f = noteHz(note);
    v.note = note;
    v.noteHz = f;
    v.velGain = std::clamp(vel, 0.0, 1.0);
    v.active = true;
    v.gate = true;
    v.envStage = 1;  // attack
    v.env = 0.0;
    // Staggered initial phases per voice for chorus-like thickness.
    const double offset = static_cast<double>(slot) * 0.6180339;
    v.phaseC = offset - std::floor(offset);
    v.phaseM = (offset * 1.7) - std::floor(offset * 1.7);
    // Carrier increment at base pitch.
    v.incC = f * invSr_;
    v.incM = f * p_.ratio * invSr_;
    // Vactrol strike: PLUCK starts at 0.4 and rises smoothly (~1.5 ms) so note
    // attacks never pop; other modes strike instantly.
    v.vactrol = (p_.lpg == 3) ? 0.8 : 0.0;
    v.plucked = (p_.lpg == 3);
    v.pluckTicks = 0;
    // Only reset filters when stealing an idle voice; active steals keep state
    // to avoid abrupt filter discontinuities.
    if (wasIdle) {
        v.lpfL.reset();
        v.lpfR.reset();
    }
}

void ComplexModule::releaseAll() {
    for (auto& v : voices_) {
        if (v.active && v.gate) {
            v.gate = false;
            v.envStage = 4;  // release
        }
    }
}

// ============================================================================
// Module lifecycle
// ============================================================================

ComplexModule::ComplexModule() {
    specs_ = {{
        {"MODE",     16, 0.0,   3.0,   0.0,  false, WidgetHint::Choice,  kModeChoices, 4},
        {"CARR",     17, 0.0,   1.0,   0.0,  false, WidgetHint::Waveform, nullptr, 0},
        {"MOD",      18, 0.0,   1.0,   0.0,  false, WidgetHint::Waveform, nullptr, 0},
        {"RATIO",    19, 0.0,   9.0,   3.0,  false, WidgetHint::Choice,  kRatioChoices, 10},
        {"FM AMT",   20, 0.0,   1.0,   0.35, false, WidgetHint::Dial,    nullptr, 0},
        {"FOLD",     21, 0.0,   1.0,   0.40, false, WidgetHint::Drive,   nullptr, 0},
        {"SYM",      22, -1.0,  1.0,   0.0,  true,  WidgetHint::Bipolar, nullptr, 0},
        {"LPG",      23, 0.0,   3.0,   0.0,  false, WidgetHint::Choice,  kLpgChoices, 4},
        {"ATK",      24, 1.0,   500.0, 5.0,  false, WidgetHint::Envelope, nullptr, 0},
        {"DEC",      25, 5.0,   2000.0, 280.0, false, WidgetHint::Envelope, nullptr, 0},
        {"SUS",      26, 0.0,   100.0, 50.0, false, WidgetHint::Envelope, nullptr, 0},
        {"REL",      27, 5.0,   3000.0, 350.0, false, WidgetHint::Envelope, nullptr, 0},
        {"CUTOFF",   28, 20.0,  18000.0, 4500.0, false, WidgetHint::Filter, nullptr, 0},
        {"RESO",     29, 0.5,   8.5,   1.6,  false, WidgetHint::Filter,   nullptr, 0},
        {"WIDTH",    30, 0.0,   1.0,   0.55, false, WidgetHint::Dial,     nullptr, 0},
        {"VOL",      31, -60.0, 0.0,   -16.0, false, WidgetHint::Level,   nullptr, 0},
    }};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    p_.mode = 0; p_.carr = 0.0; p_.mod = 0.0; p_.ratio = 2.0;
    p_.fmAmt = 0.35; p_.fold = 0.40; p_.sym = 0.0; p_.lpg = 0;
    p_.atkMs = 5.0; p_.decMs = 280.0; p_.susPct = 50.0; p_.relMs = 350.0;
    p_.cutoffHz = 4500.0; p_.reso = 1.6; p_.width = 0.55; p_.volDB = -16.0;
}

void ComplexModule::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    invSr_ = 1.0 / sr_;
    for (auto& v : voices_) {
        v.lpfL.reset(); v.lpfR.reset();
        v.dcLx1 = v.dcLy1 = 0.0;
        v.dcRx1 = v.dcRy1 = 0.0;
        v.vactrol = 0.0;
        v.active = false; v.env = 0.0;
    }
    bendSemis_ = 0.0;
    lastFiniteL_ = 0.0; lastFiniteR_ = 0.0;
    width_.prepare(sr_);
}

void ComplexModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    switch (index) {
        case 0: p_.mode = static_cast<int>(std::clamp(norm * 4.0, 0.0, 3.999)); break;
        case 1: p_.carr = norm; break;
        case 2: p_.mod = norm; break;
        case 3: p_.ratio = ratioValue(ratioIndex(norm)); break;  // quantized
        case 4: p_.fmAmt = norm; break;
        case 5: p_.fold = norm; break;
        case 6: p_.sym = -1.0 + norm * 2.0; break;   // bipolar -1..1
        case 7: p_.lpg = static_cast<int>(std::clamp(norm * 4.0, 0.0, 3.999)); break;
        case 8: p_.atkMs = normToValue(specs_[8], norm); break;
        case 9: p_.decMs = normToValue(specs_[9], norm); break;
        case 10: p_.susPct = norm * 100.0; break;
        case 11: p_.relMs = normToValue(specs_[11], norm); break;
        case 12: p_.cutoffHz = normToValue(specs_[12], norm); break;
        case 13: p_.reso = normToValue(specs_[13], norm); break;
        case 14: p_.width = norm; break;
        case 15: p_.volDB = normToValue(specs_[15], norm); break;
    }
}

void ComplexModule::reset() {
    for (auto& v : voices_) {
        v.active = false; v.env = 0.0; v.envStage = 0; v.gate = false;
        v.phaseC = 0.0; v.phaseM = 0.0; v.incC = 0.0; v.incM = 0.0;
        v.lpfL.reset(); v.lpfR.reset();
        v.dcLx1 = v.dcLy1 = 0.0; v.dcRx1 = v.dcRy1 = 0.0;
        v.vactrol = 0.0; v.plucked = false; v.pluckTicks = 0;
    }
    bendSemis_ = 0.0;
    width_.reset();
}

// ============================================================================
// Process
// ============================================================================

void ComplexModule::process(const MidiEvent* events, int n,
                            const float* /*inL*/, const float* /*inR*/,
                            float* L, float* R, int frames) {
    if (frames <= 0) return;
    if (!L || !R) return;

    // ---- Handle MIDI events ----
    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = events[static_cast<size_t>(e)];
        if (ev.type == MidiEvent::NoteOn && ev.b > 0) {
            startNote(ev.a, static_cast<double>(ev.b) / 127.0);
        } else if (ev.type == MidiEvent::NoteOff || (ev.type == MidiEvent::NoteOn && ev.b == 0)) {
            for (auto& v : voices_)
                if (v.active && v.note == ev.a) { v.gate = false; v.envStage = 4; }
        } else if (ev.type == MidiEvent::PitchBend) {
            double pv = ev.value;
            if (pv == 0.0 && ev.b != 0) pv = (static_cast<double>(ev.b) - 8192.0) / 8192.0;
            bendSemis_ = std::clamp(pv * 2.0, -2.0, 2.0);
            // Recompute increments for all active voices.
            for (auto& v : voices_) {
                if (v.active) {
                    const double f = noteHz(v.note);
                    v.incC = f * invSr_;
                    v.incM = f * p_.ratio * invSr_;
                }
            }
        }
    }

    const double dt = 1.0 / sr_;
    // Per-sample smoothing coefficients for filter cutoff/reso (zipper-free).
    const double kCut = 1.0 - std::exp(-dt / 0.005);   // 5 ms smoothing
    const double kRes = 1.0 - std::exp(-dt / 0.005);

    // ADSR rate coefficients (per-sample).
    const double atkSec = std::max(0.0005, p_.atkMs / 1000.0);
    const double decSec = std::max(0.001, p_.decMs / 1000.0);
    const double relSec = std::max(0.002, p_.relMs / 1000.0);
    const double susLvl = p_.susPct / 100.0;
    const double atkRate = 1.0 / (atkSec * sr_);
    const double decRate = (1.0 - susLvl) / (decSec * sr_);
    const double relRate = 1.0 / (relSec * sr_);

    // Vactrol coefficients.
    const double strikeCoeff = 1.0 - std::exp(-dt / kVactrolStrikeTau);
    const double decayCoeff = 1.0 - std::exp(-dt / kVactrolDecayTau);
    const double pluckCoeff = 1.0 - std::exp(-dt / kVactrolPluckTau);

    const double volGain = (p_.volDB <= -59.9) ? 0.0 : std::pow(10.0, p_.volDB / 20.0);
    const double width = p_.width;

    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);

    for (int i = 0; i < frames; ++i) {
        double mixL = 0.0, mixR = 0.0;
        int vi = 0;

        for (auto& v : voices_) {
            if (!v.active) continue;
            ++vi;

            // ---- ADSR ----
            switch (v.envStage) {
                case 1: {  // attack
                    v.env += atkRate;
                    if (v.env >= 1.0) { v.env = 1.0; v.envStage = 2; }
                    break;
                }
                case 2: {  // decay
                    v.env -= decRate;
                    if (v.env <= susLvl) { v.env = susLvl; v.envStage = 3; }
                    break;
                }
                case 3: {  // sustain
                    break;
                }
                case 4: {  // release
                    v.env -= relRate;
                    if (v.env <= 0.0) { v.env = 0.0; v.envStage = 0; v.active = false; v.gate = false; continue; }
                    break;
                }
                default: break;
            }

            // ---- Vactrol LPG envelope ----
            if (p_.lpg == 3) {  // PLUCK: smooth ~1.5 ms rise then decay regardless of gate
                if (!v.plucked) { v.vactrol = 0.4; v.plucked = true; v.pluckTicks = 0; }
                if (v.pluckTicks < 72) {  // ~1.5 ms rise at 48 kHz
                    v.vactrol += (1.0 - v.vactrol) * strikeCoeff;
                    v.pluckTicks++;
                } else {
                    v.vactrol -= v.vactrol * pluckCoeff;  // decay only
                }
            } else if (v.gate) {
                v.vactrol += (1.0 - v.vactrol) * strikeCoeff;
            } else {
                v.vactrol -= v.vactrol * decayCoeff;
            }
            v.vactrol = std::clamp(v.vactrol, 0.0, 1.0);

            // ---- Modulator phase ----
            const double prevPhaseM = v.phaseM;
            v.phaseM += v.incM;
            while (v.phaseM >= 1.0) v.phaseM -= 1.0;
            while (v.phaseM < 0.0) v.phaseM += 1.0;
            const double modOut = modWave(v.phaseM, p_.mod);

            // ---- Carrier frequency with FM ----
            double instFreq = v.noteHz;
            bool syncReset = false;
            switch (p_.mode) {
                case 0:  // LIN FM: linear frequency modulation
                    instFreq = v.noteHz * (1.0 + p_.fmAmt * modOut);
                    break;
                case 1:  // TZFM: through-zero FM (phase reverses on negative freq)
                    instFreq = v.noteHz * (1.0 + p_.fmAmt * modOut);
                    break;
                case 2:  // RM: ring modulation blend (handled at output)
                    instFreq = v.noteHz;
                    break;
                case 3:  // SYNC: hard sync on modulator wrap
                    instFreq = v.noteHz * (1.0 + p_.fmAmt * modOut);
                    break;
            }

            // ---- Carrier phase ----
            if (p_.mode == 1 && instFreq < 0.0) {
                // TZFM: phase runs backwards through zero
                v.phaseC -= std::fabs(instFreq) * invSr_;
            } else {
                v.phaseC += instFreq * invSr_;
            }
            while (v.phaseC >= 1.0) v.phaseC -= 1.0;
            while (v.phaseC < 0.0) v.phaseC += 1.0;

            // SYNC: hard reset when modulator wraps
            if (p_.mode == 3) {
                // Reliable wrap detection: if increment carried phaseM past 1.0.
                if (prevPhaseM + v.incM >= 1.0) {
                    v.phaseC = 0.0;
                }
            }

            // ---- Carrier output ----
            double carrOut = carrierWave(v.phaseC, p_.carr);

            // ---- RM blend ----
            if (p_.mode == 2) {
                carrOut = carrOut * (1.0 - p_.fmAmt + p_.fmAmt * modOut);
            }

            // ---- SYM asymmetry bias (pre-folder) ----
            carrOut += p_.sym * 0.3;

            // ---- Wavefolder ----
            carrOut = wavefold(carrOut, p_.fold);

            // ---- DC blocker (separate L/R state) ----
            carrOut = dcBlock(carrOut, v.dcLx1, v.dcLy1);

            // ---- LPG filtering / VCA ----
            double lpgGain = 1.0;
            double lpfCutoff = p_.cutoffHz;
            if (p_.lpg == 0 || p_.lpg == 1) {  // BOTH or LPF: filter active                // Vactrol modulates cutoff: open wider when vactrol is high
                const double vactrolCut = lpfCutoff * (0.3 + 0.7 * v.vactrol);
                v.lpfL.setLowpass(sr_, std::clamp(vactrolCut, 20.0, 0.42 * sr_), p_.reso);
                v.lpfR.setLowpass(sr_, std::clamp(vactrolCut, 20.0, 0.42 * sr_), p_.reso);
            }
            if (p_.lpg == 0 || p_.lpg == 2 || p_.lpg == 3) {  // BOTH, VCA, or PLUCK: vactrol gain
                lpgGain = v.vactrol;
            }
            // PLUCK mode: vactrolGain already set via v.vactrol above (fast decay)

            double outL = carrOut * lpgGain;
            double outR = carrOut * lpgGain;

            if (p_.lpg == 0 || p_.lpg == 1) {  // BOTH or LPF: apply filter
                outL = v.lpfL.process(outL);
                outR = v.lpfR.process(outR);
            }

            // ---- Envelope amplitude ----
            outL *= v.env * v.velGain;
            outR *= v.env * v.velGain;

            // ---- Stereo width (mono-compatible) ----
            const double pan = (vi % 2 == 0 ? -1.0 : 1.0) * width * 0.25;  // per-voice slot pan
            const double gl = std::sqrt(0.5 * (1.0 - pan));
            const double gr = std::sqrt(0.5 * (1.0 + pan));
            mixL += outL * gl;
            mixR += outR * gr;
        }

        mixL *= 1.1;
        mixR *= 1.1;

        // ---- Stereo width via StereoWidener (Niemitalo quadrature).
        float wL = static_cast<float>(mixL);
        float wR = static_cast<float>(mixR);
        width_.process(&wL, &wR, &wL, &wR, 1, width);
        double finalL = static_cast<double>(wL);
        double finalR = static_cast<double>(wR);

        // ---- Volume ----
        finalL *= volGain;
        finalR *= volGain;

        // ---- Finite guard ----
        if (!std::isfinite(finalL)) { finalL = 0.0; lastFiniteL_ = 0.0; }
        if (!std::isfinite(finalR)) { finalR = 0.0; lastFiniteR_ = 0.0; }

        L[static_cast<size_t>(i)] = static_cast<float>(finalL);
        R[static_cast<size_t>(i)] = static_cast<float>(finalR);
    }
}

}  // namespace expander
