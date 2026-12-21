#include "VaPolyModule.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

namespace {
// Standard PolyBLEP discontinuity correction for a phase-wrapping edge.
inline double polyblep(double t, double dt) {
    if (dt <= 0.0 || dt >= 0.5) return 0.0;
    if (t < dt) { const double x = t / dt; return x + x - x * x - 1.0; }
    if (t > 1.0 - dt) { const double x = (t - 1.0) / dt; return x * x + x + x + 1.0; }
    return 0.0;
}
// Smooth 4-way blend: SINE (0) -> TRI (1/3) -> SAW (2/3) -> SQR (1).
// Saw/square are PolyBLEP-corrected at BOTH edges (rising at 0.0, falling at
// 0.5 for square), matching stratim's correction.
inline double waveSample(double phase, double dtPhase, double wave) {
    const double sine = std::sin(6.283185307179586 * phase);
    const double tri  = (phase < 0.5) ? (4.0 * phase - 1.0) : (3.0 - 4.0 * phase);
    const double saw  = 2.0 * phase - 1.0 - polyblep(phase, dtPhase);
    const double sqr  = ((phase < 0.5) ? 1.0 : -1.0) + polyblep(phase, dtPhase) -
                        polyblep(std::fmod(phase + 0.5, 1.0), dtPhase);
    if (wave < 1.0 / 3.0) return sine * (1.0 - wave * 3.0) + tri * (wave * 3.0);
    if (wave < 2.0 / 3.0) { const double f = (wave - 1.0 / 3.0) * 3.0; return tri * (1.0 - f) + saw * f; }
    const double f = (wave - 2.0 / 3.0) * 3.0;
    return saw * (1.0 - f) + sqr * f;
}
}  // namespace

VaPolyModule::VaPolyModule() {
    // Page A: wave/osc/filter. Page B: ADSR/mod/width/vol. No duplicated filter controls.
    specs_ = {{
        {"WAVE",    16, 0.0, 1.0, 0.0, false, WidgetHint::Waveform},
        {"DETUNE",  17, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"SUB",     18, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"CUTOFF",  19, 20.0, 18000.0, 3000.0, false, WidgetHint::Filter},
        {"RESO",    20, 0.5, 8.5, 2.0, false, WidgetHint::Filter},
        {"ENVMOD",  21, 0.0, 100.0, 40.0, false, WidgetHint::Envelope},
        {"DRIVE",   22, 0.0, 1.0, 0.0, false, WidgetHint::Drive},
        {"WIDTH",   23, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"ATK",     24, 0.5, 500.0, 5.0, false, WidgetHint::Envelope},
        {"DEC",     25, 5.0, 2000.0, 300.0, false, WidgetHint::Envelope},
        {"SUS",     26, 0.0, 100.0, 70.0, false, WidgetHint::Envelope},
        {"REL",     27, 5.0, 3000.0, 300.0, false, WidgetHint::Envelope},
        {"GLIDE",   28, 0.0, 200.0, 20.0, false, WidgetHint::Envelope},
        {"PAN",     29, -1.0, 1.0, 0.0, true, WidgetHint::Bipolar},
        {"SPREAD",  30, 0.0, 50.0, 10.0, false, WidgetHint::Dial},
        {"VOL",     31, -60.0, 0.0, 0.0, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
}

void VaPolyModule::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    for (auto& v : voices_) { v.lp.setLowpass(sr_, 3000.0, 2.0); v.lp.reset(); }
    width_.prepare(sr_);
}

void VaPolyModule::reset() {
    for (auto& v : voices_) { v.active = false; v.amp = 0.0; v.flt = 0.0; v.curFreq = 0.0; v.targetFreq = 0.0; v.lp.reset(); }
    width_.reset();
    lastFreq_ = 0.0;
}

void VaPolyModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
}

double VaPolyModule::adsr(double& env, double a, double d, double s, double r, bool gate, double dt) {
    // Enforce a short minimum attack so ATK=0 never produces a 1-sample click.
    a = std::max(a, 2.5);
    const double ca = 1.0 - std::exp(-dt / (0.001 * a));
    const double cd = 1.0 - std::exp(-dt / (0.001 * d));
    const double cr = 1.0 - std::exp(-dt / (0.001 * r));
    if (gate) {
        // Smooth attack from the CURRENT level; clamp at 1.0 so decay actually starts.
        if (env < 1.0) { env += (1.0 - env) * ca; if (env > 0.99) env = 1.0; }
        else env += (s - env) * cd;
    } else {
        env += (0.0 - env) * cr;
    }
    return env;
}

int VaPolyModule::allocVoice(int note) {
    // 1) free voice
    for (int i = 0; i < 8; ++i)
        if (!voices_[static_cast<size_t>(i)].active && voices_[static_cast<size_t>(i)].amp < 1e-4) return i;
    // 2) quietest releasing voice
    int best = -1; double q = 2.0;
    for (int i = 0; i < 8; ++i) {
        const Voice& v = voices_[static_cast<size_t>(i)];
        if (!v.active && v.amp < q) { q = v.amp; best = i; }
    }
    if (best >= 0) return best;
    // 3) quietest active voice (true steal only when all 8 busy)
    best = 0; q = 2.0;
    for (int i = 0; i < 8; ++i) {
        if (voices_[static_cast<size_t>(i)].amp < q) { q = voices_[static_cast<size_t>(i)].amp; best = i; }
    }
    (void)note;
    return best;
}

void VaPolyModule::process(const MidiEvent* evts, int n,
                           const float* inL, const float* inR,
                           float* L, float* R, int frames) {
    (void)inL; (void)inR;
    const double dt = 1.0 / sr_;
    const double wave = norm_[0];
    // Single DETUNE knob drives both the Osc2 blend (thickness) and its pitch offset.
    const double mix = norm_[1];
    const double detuneCents = norm_[1] * 50.0;
    const double subLevel = norm_[2];
    const double cutoff = 20.0 * std::pow(900.0, norm_[3]);
    const double reso = normToValue(specs_[4], norm_[4]);
    const double resoComp = 1.0 / (1.0 + 0.18 * std::max(0.0, reso - 1.0));
    const double fAmt = norm_[5];  // ENVMOD 0..1 (scales the filter envelope; 0 = none)
    const double drive = 1.0 + norm_[6] * 4.0;
    const double width = norm_[7];
    const double ampA = normToValue(specs_[8], norm_[8]);
    const double ampD = normToValue(specs_[9], norm_[9]);
    const double ampS = norm_[10] * 0.01;
    const double ampR = normToValue(specs_[11], norm_[11]);
    const double glide = normToValue(specs_[12], norm_[12]);
    (void)glide;
    const double pan = normToValue(specs_[13], norm_[13]);
    const double spread = normToValue(specs_[14], norm_[14]);
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0) * resoComp;

    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = evts[e];
        if (ev.type == MidiEvent::NoteOn && ev.b > 0) {
            const int slot = allocVoice(ev.a);
            Voice& v = voices_[static_cast<size_t>(slot)];
            const bool sameNote = (v.note == ev.a);
            v.active = true;
            v.note = ev.a;
            const double f = 440.0 * std::pow(2.0, (ev.a - 69) / 12.0);
            // Do NOT hard-reset phase on same-note retrigger; start attack from current amp.
            if (!sameNote) { v.p1 = 0.0; v.p2 = 0.0; v.p3 = 0.0; v.amp = 0.0; v.flt = 0.0; }
            v.targetFreq = f;
            if (glide > 0.1 && lastFreq_ > 0.0) {
                v.curFreq = (sameNote && v.curFreq > 0.0) ? v.curFreq : lastFreq_;
            } else {
                v.curFreq = f;
            }
            lastFreq_ = f;
            v.i1 = v.curFreq / sr_;
            v.i2 = v.curFreq * std::pow(2.0, (spread + detuneCents) / 1200.0) / sr_;
            v.i3 = v.curFreq * 0.5 / sr_;  // SUB: one octave down
            v.cut = std::clamp(cutoff, 20.0, 0.42 * sr_);
            v.res = std::clamp(reso, 0.5, 8.5);
            v.lp.setLowpass(sr_, v.cut, v.res);
            if (!sameNote) v.lp.reset();
        } else if (ev.type == MidiEvent::NoteOff || (ev.type == MidiEvent::NoteOn && ev.b == 0)) {
            for (auto& v : voices_) if (v.active && v.note == ev.a) v.active = false;  // release
        }
    }

    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);
    const double gl = std::sqrt(0.5 * (1.0 - pan));
    const double gr = std::sqrt(0.5 * (1.0 + pan));

    for (int i = 0; i < frames; ++i) {
        double s = 0.0;
        for (auto& v : voices_) {
            const bool gate = v.active;
            v.amp = adsr(v.amp, ampA, ampD, ampS, ampR, gate, dt);
            v.flt = adsr(v.flt, ampA, ampD, ampS, ampR, gate, dt);
            if (!gate && v.amp < 1e-4) { v.amp = 0.0; v.flt = 0.0; continue; }
            const double targetF = std::clamp(cutoff * std::pow(2.0, v.flt * fAmt * 4.0), 20.0, 0.42 * sr_);
            const double k = 1.0 - std::exp(-dt / 0.020);
            v.cut += (targetF - v.cut) * k;
            v.res += (std::clamp(reso, 0.5, 8.5) - v.res) * k;
            v.lp.setLowpass(sr_, v.cut, v.res);
            // GLIDE: smooth curFreq toward targetFreq when glide > 0.1 ms.
            if (glide > 0.1 && std::fabs(v.curFreq - v.targetFreq) > 1e-4) {
                const double glideCoeff = 1.0 - std::exp(-dt / (0.001 * glide));
                v.curFreq += (v.targetFreq - v.curFreq) * glideCoeff;
                v.i1 = v.curFreq / sr_;
                v.i2 = v.curFreq * std::pow(2.0, (spread + detuneCents) / 1200.0) / sr_;
                v.i3 = v.curFreq * 0.5 / sr_;
            }
            v.p1 += v.i1; if (v.p1 >= 1.0) v.p1 -= 1.0;
            v.p2 += v.i2; if (v.p2 >= 1.0) v.p2 -= 1.0;
            v.p3 += v.i3; if (v.p3 >= 1.0) v.p3 -= 1.0;
            const double o1 = waveSample(v.p1, v.i1, wave);
            const double o2 = waveSample(v.p2, v.i2, wave);
            const double sub = waveSample(v.p3, v.i3, wave);
            const double osc = o1 * (1.0 - mix) + o2 * mix + sub * subLevel;
            s += std::tanh(v.lp.process(osc) * drive) * v.amp;
        }
        s *= vol * 0.3;
        // Apply stereo width via StereoWidener.
        float outLf = static_cast<float>(s * gl);
        float outRf = static_cast<float>(s * gr);
        width_.process(&outLf, &outRf, &outLf, &outRf, 1, width);
        L[i] = outLf;
        R[i] = outRf;
    }
}

}  // namespace expander