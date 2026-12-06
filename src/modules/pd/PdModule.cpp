#include "PdModule.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif



#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

PdModule::PdModule() {
    // Page A: shape + filter. Page B: ADSR + drive/fold/width/vol. No duplicate filter.
    specs_ = {{
        {"AMOUNT",  16, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"CURVE",    17, 0.0, 5.0, 0.0, false, WidgetHint::PdCurve, nullptr, 6},
        {"DETUNE",  18, 0.0, 1.0, 0.2, false, WidgetHint::Dial},
        {"RATIO",   19, 0.25, 8.0, 1.0, false, WidgetHint::Dial},
        {"CUTOFF",    20, 20.0, 18000.0, 4000.0, false, WidgetHint::Filter},
        {"RESO",    21, 0.5, 8.5, 2.0, false, WidgetHint::Filter},
        {"ENVMOD",  22, 0.0, 100.0, 30.0, false, WidgetHint::Envelope},
        {"OCTAVE",  23, -2.0, 2.0, 0.0, true, WidgetHint::Bipolar},
        {"ATK",     24, 0.5, 500.0, 5.0, false, WidgetHint::Envelope},
        {"DEC",     25, 5.0, 2000.0, 300.0, false, WidgetHint::Envelope},
        {"SUS",     26, 0.0, 100.0, 70.0, false, WidgetHint::Envelope},
        {"REL",     27, 5.0, 3000.0, 400.0, false, WidgetHint::Envelope},
        {"DRIVE",   28, 0.0, 1.0, 0.0, false, WidgetHint::Drive},
        {"FOLD",    29, 0.0, 1.0, 0.0, false, WidgetHint::Drive},
        {"WIDTH",   30, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"VOL",     31, -60.0, 0.0, 0.0, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    curve_ = 0;
}

void PdModule::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    for (auto& v : voices_) { v.lp.setLowpass(sr_, 4000.0, 2.0); v.lp.reset(); }
}

void PdModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 1) curve_ = std::clamp(static_cast<int>(std::round(normToValue(specs_[1], norm_[1]))), 0, 5);
}

double PdModule::adsr(double& env, double a, double d, double s, double r, bool gate, double dt) {
    a = std::max(a, 2.5);
    const double ca = 1.0 - std::exp(-dt / (0.001 * a));
    const double cd = 1.0 - std::exp(-dt / (0.001 * d));
    const double cr = 1.0 - std::exp(-dt / (0.001 * r));
    if (gate) { if (env < 1.0) { env += (1.0 - env) * ca; if (env > 0.99) env = 1.0; } else env += (s - env) * cd; }
    else env += (0.0 - env) * cr;
    return env;
}

double PdModule::curve(double p, int type, double amount) const {
    const double saw = 2.0 * p - 1.0;
    const double sqr = (p < 0.5) ? 1.0 : -1.0;
    switch (type) {
        case 0: {  // Saw warp
            const double w = std::min(2.0 * p, 0.5) + 0.6666667 * std::max(p - 0.25, 0.0) - p;
            return (p + amount * w) * 2.0 - 1.0;
        }
        case 1: {  // Square warp
            const double w = std::min(2.0 * p, 0.5) + 2.0 * std::max(p - 0.75, 0.0) - p;
            return (p + amount * w) * 2.0 - 1.0;
        }
        case 2: {  // Pulse
            const double pw = 0.1 + amount * 0.8;
            return (p < pw) ? 1.0 : -1.0;
        }
        case 3:    // Double-sine
            return std::sin(2.0 * M_PI * p) * (0.5 + amount * 0.5);
        case 4:    // Half-sine
            return (p < 0.5) ? std::sin(2.0 * M_PI * p) : 0.0;
        default: { // Resonant
            const double w = std::min(6.0 * p, 0.5) + 0.5454545 * std::max(p - 0.0833333, 0.0) - p;
            return (p + amount * w) * 2.0 - 1.0;
        }
    }
    (void)saw; (void)sqr;
}

int PdModule::allocVoice() {
    for (int i = 0; i < 8; ++i)
        if (!voices_[static_cast<size_t>(i)].active && voices_[static_cast<size_t>(i)].amp < 1e-4) return i;
    int best = -1; double q = 2.0;
    for (int i = 0; i < 8; ++i) { const Voice& v = voices_[static_cast<size_t>(i)]; if (!v.active && v.amp < q) { q = v.amp; best = i; } }
    if (best >= 0) return best;
    best = 0; q = 2.0;
    for (int i = 0; i < 8; ++i) if (voices_[static_cast<size_t>(i)].amp < q) { q = voices_[static_cast<size_t>(i)].amp; best = i; }
    return best;
}

void PdModule::process(const MidiEvent* evts, int n,
                       const float* inL, const float* inR,
                       float* L, float* R, int frames) {
    (void)inL; (void)inR;
    const double dt = 1.0 / sr_;
    const double amount = norm_[0];
    const double detune = normToValue(specs_[2], norm_[2]);
    const double ratio = normToValue(specs_[3], norm_[3]);
    const double cutoff = 20.0 * std::pow(900.0, norm_[4]);
    const double reso = normToValue(specs_[5], norm_[5]);
    const double resoComp = 1.0 / (1.0 + 0.18 * std::max(0.0, reso - 1.0));
    const double envAmt = norm_[6] * 0.01;
    const double octave = normToValue(specs_[7], norm_[7]);
    const double atk = normToValue(specs_[8], norm_[8]);
    const double dec = normToValue(specs_[9], norm_[9]);
    const double sus = norm_[10] * 0.01;
    const double rel = normToValue(specs_[11], norm_[11]);
    const double drive = 1.0 + norm_[12] * 3.0;
    const double fold = norm_[13];
    const double width = norm_[14];
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0) * resoComp;

    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = evts[e];
        if (ev.type == MidiEvent::NoteOn && ev.b > 0) {
            const int slot = allocVoice();
            Voice& v = voices_[static_cast<size_t>(slot)];
            const bool sameNote = (v.note == ev.a);
            v.active = true; v.note = ev.a;
            const double f = 440.0 * std::pow(2.0, (ev.a - 69) / 12.0 + octave);
            if (!sameNote) { v.p1 = 0.0; v.p2 = 0.0; v.amp = 0.0; v.flt = 0.0; }
            v.i1 = f / sr_;
            v.i2 = f * std::pow(2.0, detune * 0.03) / sr_;
            v.cut = std::clamp(cutoff, 20.0, 0.42 * sr_);
            v.res = std::clamp(reso, 0.5, 8.5);
            v.lp.setLowpass(sr_, v.cut, v.res); if (!sameNote) v.lp.reset();
        } else if (ev.type == MidiEvent::NoteOff || (ev.type == MidiEvent::NoteOn && ev.b == 0)) {
            for (auto& v : voices_) if (v.active && v.note == ev.a) v.active = false;
        }
    }

    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);
    const double gl = std::sqrt(0.5 * (1.0 - width));
    const double gr = std::sqrt(0.5 * (1.0 + width));

    for (int i = 0; i < frames; ++i) {
        double s = 0.0;
        for (auto& v : voices_) {
            const bool gate = v.active;
            v.amp = adsr(v.amp, atk, dec, sus, rel, gate, dt);
            v.flt = adsr(v.flt, atk, dec, envAmt, rel, gate, dt);
            if (!gate && v.amp < 1e-4) { v.amp = 0.0; v.flt = 0.0; continue; }
            const double targetF = std::clamp(cutoff * std::pow(2.0, v.flt * 4.0), 20.0, 0.42 * sr_);
            const double k = 1.0 - std::exp(-dt / 0.020);
            v.cut += (targetF - v.cut) * k;
            v.res += (std::clamp(reso, 0.5, 8.5) - v.res) * k;
            v.lp.setLowpass(sr_, v.cut, v.res);
            v.p1 += v.i1; if (v.p1 >= 1.0) v.p1 -= 1.0;
            v.p2 += v.i2; if (v.p2 >= 1.0) v.p2 -= 1.0;
            const double c1 = curve(v.p1, curve_, amount);
            const double c2 = curve(v.p2, curve_, amount);
            const double mod = std::sin(2.0 * M_PI * v.p1 * ratio) * amount * 0.5;
            s += v.lp.process((c1 + c2) * 0.5 + mod) * v.amp;
        }
        double out = s * drive;
        if (fold > 0.0) { const double lim = 1.0 - fold * 0.5; out = std::clamp(out, -lim, lim); }
        out = std::tanh(out) * vol * 0.18;  // balanced per-voice gain staging
        L[i] = static_cast<float>(out * gl);
        R[i] = static_cast<float>(out * gr);
    }
}

void PdModule::reset() {
    for (auto& v : voices_) { v.active = false; v.amp = 0.0; v.flt = 0.0; v.lp.reset(); }
}

}  // namespace expander