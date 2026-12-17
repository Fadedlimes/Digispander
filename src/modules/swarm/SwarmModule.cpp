#include "SwarmModule.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

namespace {
constexpr double kPi = 3.14159265358979323846;
const char* const kClusterNames[6] = {"UNISON", "OCTAVE", "FIFTHS", "CLUSTR", "HARM", "CHAOS"};

double midiHz(int note) { return 440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0); }

// Cluster ratio for oscillator k at the given spread (0..1). Every mode
// blends smoothly from ratio 1.0 at spread=0 to its full interval set.
double clusterRatio(int k, int cluster, double spread) {
    static constexpr double kUnisonCents[9] = {-100, -75, -50, -25, 0, 25, 50, 75, 100};
    static constexpr double kOctaveSemis[9] = {-12, 0, 12, -12, 0, 12, 24, 0, -12};
    static constexpr double kFifthsSemis[9] = {0, -12, 7, 12, -5, 19, 24, -17, 7};
    static constexpr double kClustrSemis[9] = {-2.0, -1.0, -0.5, 0.0, 0.5, 1.0, 1.5, 2.0, -2.5};
    static constexpr double kChaos[9] = {1.0, 1.483, 2.272, 3.741, 0.693, 5.01, 7.512, 1.19, 4.33};
    const double s = std::clamp(spread, 0.0, 1.0);
    switch (cluster) {
        case 0:  // UNISON: symmetric detune, up to +/-100 cents
            return std::pow(2.0, kUnisonCents[k] * s / 1200.0);
        case 1:  // OCTAVE: sub / unison / octave / 2-octave stack
            return std::pow(2.0, kOctaveSemis[k] * s / 12.0);
        case 2:  // FIFTHS: stacked fifths and octaves
            return std::pow(2.0, kFifthsSemis[k] * s / 12.0);
        case 3:  // CLUSTR: tight dense micro-chord
            return std::pow(2.0, kClustrSemis[k] * s / 12.0);
        case 4:  // HARM: harmonic series 1..9
            return 1.0 + static_cast<double>(k) * s;
        case 5:  // CHAOS: inharmonic prime-like ratios
        default:
            return 1.0 + (kChaos[k] - 1.0) * s;
    }
}
}  // namespace

SwarmModule::SwarmModule() {
    specs_[0] = {"WAVE",    16, 0.0,   1.0,    0.55,  false, WidgetHint::Waveform,  nullptr, 0};
    specs_[1] = {"CLUSTER", 17, 0.0,   5.0,    0.0,   false, WidgetHint::Choice,    kClusterNames, 6};
    specs_[2] = {"SPREAD",  18, 0.0,   1.0,    0.30,  false, WidgetHint::Dial,      nullptr, 0};
    specs_[3] = {"SWARM",   19, 0.0,   1.0,    0.25,  false, WidgetHint::Dial,      nullptr, 0};
    specs_[4] = {"FLUTTER", 20, 0.0,   1.0,    0.25,  false, WidgetHint::Dial,      nullptr, 0};
    specs_[5] = {"CUTOFF",  21, 20.0,  18000.0, 3200.0, false, WidgetHint::Filter,  nullptr, 0};
    specs_[6] = {"RESO",    22, 0.5,   8.5,    1.4,   false, WidgetHint::Filter,    nullptr, 0};
    specs_[7] = {"ENVMOD",  23, 0.0,   1.0,    0.35,  false, WidgetHint::Dial,      nullptr, 0};
    specs_[8]  = {"ATK",   78, 1.0,   500.0,  15.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[9]  = {"DEC",   79, 5.0,   2000.0, 400.0, false, WidgetHint::Envelope, nullptr, 0};
    specs_[10] = {"SUS",   80, 0.0,   100.0,  80.0,  false, WidgetHint::Envelope, nullptr, 0};
    specs_[11] = {"REL",   81, 5.0,   3000.0, 500.0, false, WidgetHint::Envelope, nullptr, 0};
    specs_[12] = {"CROSS", 82, 0.0,   1.0,    0.0,   false, WidgetHint::Dial,     nullptr, 0};
    specs_[13] = {"WIDTH", 83, 0.0,   1.0,    0.65,  false, WidgetHint::Dial,     nullptr, 0};
    specs_[14] = {"OCTAVE", 84, -2.0, 2.0,    0.0,   true,  WidgetHint::Bipolar,  nullptr, 0};
    specs_[15] = {"VOL",   85, -60.0, 0.0,    0.0,   false, WidgetHint::Level,    nullptr, 0};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    for (auto& v : voices_)
        for (int k = 0; k < kOscs; ++k)
            v.rng[static_cast<size_t>(k)] = 22222u + static_cast<uint32_t>(k) * 2654435761u;
}

void SwarmModule::prepare(double sampleRate, int) {
    sr_ = sampleRate;
    reset();
}

void SwarmModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
}

void SwarmModule::reset() {
    for (auto& v : voices_) {
        v.stage = kIdle;
        v.env = 0.0;
        v.note = -1;
        v.phase.fill(0.0);
        v.curHz.fill(0.0);
        v.flutter.fill(0.0);
        v.prevOsc = 0.0;
        v.lpL.reset();
        v.lpR.reset();
    }
    nextVoice_ = 0;
    lastNoteHz_ = -1.0;
    bendSemis_ = 0.0;
}

int SwarmModule::allocVoice() {
    for (int i = 0; i < kVoices; ++i)
        if (voices_[static_cast<size_t>(i)].stage == kIdle) return i;
    const int v = nextVoice_;
    nextVoice_ = (nextVoice_ + 1) % kVoices;
    return v;
}

void SwarmModule::triggerVoice(Voice& v, int note, double vel, double baseHz) {
    v.note = note;
    v.vel = std::clamp(vel, 0.0, 1.0);
    v.stage = kAttack;
    v.env = 0.0;
    v.prevOsc = 0.0;
    // SWARM seeding: start every oscillator's base Hz at the PREVIOUS
    // note's base frequency so a note jump sweeps the whole cluster
    // toward the new note at staggered time constants. First note ever
    // (lastNoteHz_ <= 0) and SWARM ~ 0 snap straight to target.
    const bool seedFromLast = lastNoteHz_ > 0.0 && norm_[3] > 0.001;
    for (int k = 0; k < kOscs; ++k) {
        uint32_t s = v.rng[static_cast<size_t>(k)] ^ (static_cast<uint32_t>(note + 1) * 40503u) ^
                     (static_cast<uint32_t>(k + 1) * 2654435761u);
        v.rng[static_cast<size_t>(k)] = s != 0 ? s : 22222u;
        v.phase[static_cast<size_t>(k)] = static_cast<double>(v.rng[static_cast<size_t>(k)] % 10000u) * 0.0001;
        v.flutter[static_cast<size_t>(k)] = 0.0;
        v.curHz[static_cast<size_t>(k)] = seedFromLast ? lastNoteHz_ : baseHz;
    }
    lastNoteHz_ = baseHz;
    // Filter smoothers start at the static (env=0) cutoff: no stale sweep.
    v.cutSmooth = std::clamp(20.0 * std::pow(900.0, norm_[5]), 20.0, 0.42 * sr_);
    v.resSmooth = std::clamp(normToValue(specs_[6], norm_[6]), 0.5, 8.5);
    v.lpL.setLowpass(sr_, static_cast<float>(v.cutSmooth), static_cast<float>(v.resSmooth));
    v.lpR.setLowpass(sr_, static_cast<float>(v.cutSmooth), static_cast<float>(v.resSmooth));
    v.lpL.reset();
    v.lpR.reset();
}

double SwarmModule::polyblep(double t, double dt) const {
    if (dt <= 0.0) return 0.0;
    if (t < dt) {
        const double x = t / dt;
        return x + x - x * x - 1.0;
    }
    if (t > 1.0 - dt) {
        const double x = (t - 1.0) / dt;
        return x * x + x + x + 1.0;
    }
    return 0.0;
}

double SwarmModule::oscSample(double phase, double inc, double wave) const {
    const double sine = std::sin(2.0 * kPi * phase);
    const double tri = phase < 0.5 ? (4.0 * phase - 1.0) : (3.0 - 4.0 * phase);
    const double saw = 2.0 * phase - 1.0 - polyblep(phase, inc);
    const double sqr = (phase < 0.5 ? 1.0 : -1.0) + polyblep(phase, inc) -
                       polyblep(std::fmod(phase + 0.5, 1.0), inc);
    // Smooth 4-way morph: SINE -> TRI -> SAW -> SQR.
    double x = std::clamp(wave, 0.0, 1.0) * 3.0;
    if (x < 1.0) return sine * (1.0 - x) + tri * x;
    if (x < 2.0) {
        x -= 1.0;
        return tri * (1.0 - x) + saw * x;
    }
    x -= 2.0;
    return saw * (1.0 - x) + sqr * x;
}

void SwarmModule::process(const MidiEvent* events, int n, const float*, const float*,
                          float* L, float* R, int frames) {
    if (!L || !R || frames <= 0) return;

    // Per-block control snapshot.
    const double wave = norm_[0];
    const int cluster = std::clamp(choiceIndex(6, norm_[1]), 0, 5);
    const double spread = norm_[2];
    const double swarmVal = norm_[3];
    const double flutterAmt = norm_[4];
    const double baseCut = std::clamp(20.0 * std::pow(900.0, norm_[5]), 20.0, 0.42 * sr_);
    const double reso = std::clamp(normToValue(specs_[6], norm_[6]), 0.5, 8.5);
    const double resoComp = 1.0 / (1.0 + 0.18 * std::max(0.0, reso - 1.0));
    const double envmod = norm_[7];
    const double atkSec = std::max(0.0002, normToValue(specs_[8], norm_[8]) / 1000.0);
    const double decSec = std::max(0.0005, normToValue(specs_[9], norm_[9]) / 1000.0);
    const double susLvl = std::clamp(normToValue(specs_[10], norm_[10]) / 100.0, 0.0, 1.0);
    const double relSec = std::max(0.002, normToValue(specs_[11], norm_[11]) / 1000.0);
    const double atkRate = 1.0 / (atkSec * sr_);
    const double decRate = (1.0 - susLvl) / (decSec * sr_);
    const double relRate = 1.0 / (relSec * sr_);
    const double cross = norm_[12];
    const double width = norm_[13];
    const double octaveMult = std::pow(2.0, static_cast<double>(std::lround(normToValue(specs_[14], norm_[14]))));
    const double volDb = normToValue(specs_[15], norm_[15]);
    const double volGain = volDb <= -59.9 ? 0.0 : std::pow(10.0, volDb / 20.0);
    const double bendMult = std::pow(2.0, bendSemis_ / 12.0);
    const double kSmooth = 1.0 - std::exp(-(1.0 / sr_) / 0.018);
    const double flutterCoeff = 1.0 - std::exp(-2.0 * kPi * 2.0 / sr_);

    // Cluster ratios + SWARM slew coefficients for this block.
    double ratio[kOscs];
    double slewCoeff[kOscs];
    {
        const double swarmMs = swarmVal * 900.0;
        for (int k = 0; k < kOscs; ++k) {
            ratio[k] = clusterRatio(k, cluster, spread);
            if (swarmVal <= 0.001) {
                slewCoeff[k] = 1.0;  // snap
            } else {
                const double tauSec = std::max(1e-4, (swarmMs / 1000.0) * (0.25 + 0.28 * k));
                slewCoeff[k] = 1.0 - std::exp(-1.0 / (tauSec * sr_));
            }
        }
    }
    double panGl[kOscs], panGr[kOscs];
    for (int k = 0; k < kOscs; ++k) {
        const double pan = kOscPan[k] * width;
        panGl[k] = std::sqrt(0.5 * (1.0 - pan));
        panGr[k] = std::sqrt(0.5 * (1.0 + pan));
    }

    // Events at block start (engine slicing delivers offset-correct blocks).
    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = events[e];
        if (ev.type == MidiEvent::NoteOn && ev.b > 0) {
            const int slot = allocVoice();
            const double baseHz = midiHz(std::clamp(ev.a, 0, 127)) * octaveMult * bendMult;
            triggerVoice(voices_[static_cast<size_t>(slot)], ev.a, static_cast<double>(ev.b) / 127.0, baseHz);
        } else if (ev.type == MidiEvent::NoteOff || (ev.type == MidiEvent::NoteOn && ev.b == 0)) {
            for (auto& v : voices_)
                if (v.stage != kIdle && v.note == ev.a) v.stage = kRelease;
        } else if (ev.type == MidiEvent::PitchBend) {
            double pv = ev.value;
            if (pv == 0.0 && ev.b != 0) pv = (static_cast<double>(ev.b) - 8192.0) / 8192.0;
            bendSemis_ = std::clamp(pv * 2.0, -2.0, 2.0);
        }
    }

    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);
    const double invOscs = 1.0 / static_cast<double>(kOscs);

    for (int i = 0; i < frames; ++i) {
        double sumL = 0.0, sumR = 0.0;
        for (auto& v : voices_) {
            if (v.stage == kIdle) continue;
            // Linear ADSR (peak-normalized; sustain = SUS level). The same
            // env state drives the filter bump exactly once: no
            // double-scaling, and ENVMOD == 0 means zero bump at all times.
            switch (v.stage) {
                case kAttack:
                    v.env += atkRate;
                    if (v.env >= 1.0) { v.env = 1.0; v.stage = kDecay; }
                    break;
                case kDecay:
                    v.env -= decRate;
                    if (v.env <= susLvl) { v.env = susLvl; v.stage = kSustain; }
                    break;
                case kSustain:
                    break;
                case kRelease:
                    v.env -= relRate;
                    if (v.env <= 0.0) {
                        v.env = 0.0;
                        v.stage = kIdle;
                        continue;
                    }
                    break;
                default:
                    break;
            }

            // Per-voice stereo filter: 18 ms smoothing toward the
            // envelope-modulated target with resonance compensation.
            const double targetCut = std::clamp(baseCut * std::pow(2.0, v.env * envmod * 4.0), 20.0, 0.42 * sr_);
            v.cutSmooth += (targetCut - v.cutSmooth) * kSmooth;
            v.resSmooth += (reso - v.resSmooth) * kSmooth;
            v.lpL.setLowpass(sr_, static_cast<float>(v.cutSmooth), static_cast<float>(v.resSmooth));
            v.lpR.setLowpass(sr_, static_cast<float>(v.cutSmooth), static_cast<float>(v.resSmooth));
            const double targetBase = midiHz(v.note) * octaveMult * std::pow(2.0, bendSemis_ / 12.0);

            double vl = 0.0, vr = 0.0;
            double prev = v.prevOsc;
            for (int k = 0; k < kOscs; ++k) {
                const size_t kk = static_cast<size_t>(k);
                // SWARM slew: staggered convergence toward the target base.
                v.curHz[kk] += (targetBase - v.curHz[kk]) * slewCoeff[k];
                if (!std::isfinite(v.curHz[kk])) v.curHz[kk] = targetBase;
                // FLUTTER: per-oscillator smoothed random walk, +/-35 cents.
                uint32_t s = v.rng[kk];
                if (s == 0) s = 22222u;
                s ^= s << 13;
                s ^= s >> 17;
                s ^= s << 5;
                v.rng[kk] = s;
                const double white = static_cast<double>(s >> 8) / 8388608.0 - 1.0;
                v.flutter[kk] += flutterCoeff * (white - v.flutter[kk]);
                const double flutCents = std::clamp(v.flutter[kk] * 6.0, -1.0, 1.0) * flutterAmt * 35.0;
                const double flutMult = std::pow(2.0, flutCents / 1200.0);

                const double freq = std::clamp(v.curHz[kk] * ratio[k] * flutMult, 1.0, 0.45 * sr_);
                const double inc = freq / sr_;
                double& ph = v.phase[kk];
                ph += inc;
                if (ph >= 1.0) ph -= 1.0;
                // CROSS: neighbor cross-phase modulation chain.
                double phEff = ph + cross * 0.15 * prev;
                phEff -= std::floor(phEff);
                const double osc = oscSample(phEff, inc, wave);
                prev = osc;
                vl += osc * panGl[k];
                vr += osc * panGr[k];
            }
            v.prevOsc = prev;
            const double vg = v.env * v.vel * invOscs * resoComp;
            sumL += v.lpL.process(static_cast<float>(vl * vg));
            sumR += v.lpR.process(static_cast<float>(vr * vg));
        }
        L[i] = static_cast<float>(std::isfinite(sumL) ? sumL * volGain : 0.0);
        R[i] = static_cast<float>(std::isfinite(sumR) ? sumR * volGain : 0.0);
    }
}

}  // namespace expander
