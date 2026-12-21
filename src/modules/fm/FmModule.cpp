#include "FmModule.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif



#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

FmModule::FmModule() {
    // Page A: core FM. Page B: filter + amp ADSR. No OPS dead-zone (folded into ALGO).
    specs_ = {{
        {"ALGO",       16, 0.0, 7.0, 0.0, false, WidgetHint::AlgoDiagram},
        {"OP2 RATIO",  17, 0.0, 1.0, 0.5, false, WidgetHint::Choice},
        {"OP3 RATIO",  18, 0.0, 1.0, 0.5, false, WidgetHint::Choice},
        {"OP4 RATIO",  19, 0.0, 1.0, 0.5, false, WidgetHint::Choice},
        {"MOD DEPTH",  20, 0.0, 1.0, 0.35, false, WidgetHint::Dial},
        {"MOD DECAY",  21, 5.0, 2000.0, 400.0, false, WidgetHint::Envelope},
        {"FEEDBACK",   22, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"TONE",       23, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        // Page B slots 0..3 = ATK -> DEC -> SUS -> REL (CC 78..81), VOL in slot 7 (CC 85).
        {"ATK",        24, 0.5, 500.0, 5.0, false, WidgetHint::Envelope},
        {"DEC",        25, 5.0, 2000.0, 300.0, false, WidgetHint::Envelope},
        {"SUS",        26, 0.0, 100.0, 70.0, false, WidgetHint::Envelope},
        {"REL",        27, 5.0, 3000.0, 400.0, false, WidgetHint::Envelope},
        {"CUTOFF",     28, 20.0, 18000.0, 8000.0, false, WidgetHint::Filter},
        {"RESO",       29, 0.5, 8.5, 1.5, false, WidgetHint::Filter},
        {"ENVMOD",     30, 0.0, 100.0, 30.0, false, WidgetHint::Envelope},
        {"VOL",        31, -60.0, 0.0, 0.0, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    ops_ = 3; algo_ = 0;
}

void FmModule::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    for (auto& v : voices_) { v.lp.setLowpass(sr_, 8000.0, 1.5); v.lp.reset(); }
}

void FmModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 0) {
        const int a = choiceQuantize("ALGO", norm_[0]);
        ops_ = (a < 4) ? 3 : 4;
        algo_ = a % 4;
    }
}

double FmModule::adsr(double& env, double a, double d, double s, double r, bool gate, double dt) {
    a = std::max(a, 2.5);
    const double ca = 1.0 - std::exp(-dt / (0.001 * a));
    const double cd = 1.0 - std::exp(-dt / (0.001 * d));
    const double cr = 1.0 - std::exp(-dt / (0.001 * r));
    if (gate) { if (env < 1.0) { env += (1.0 - env) * ca; if (env > 0.99) env = 1.0; } else env += (s - env) * cd; }
    else env += (0.0 - env) * cr;
    return env;
}

int FmModule::allocVoice() {
    for (int i = 0; i < 8; ++i)
        if (!voices_[static_cast<size_t>(i)].active && voices_[static_cast<size_t>(i)].amp < 1e-4) return i;
    int best = -1; double q = 2.0;
    for (int i = 0; i < 8; ++i) { const Voice& v = voices_[static_cast<size_t>(i)]; if (!v.active && v.amp < q) { q = v.amp; best = i; } }
    if (best >= 0) return best;
    best = 0; q = 2.0;
    for (int i = 0; i < 8; ++i) if (voices_[static_cast<size_t>(i)].amp < q) { q = voices_[static_cast<size_t>(i)].amp; best = i; }
    return best;
}

void FmModule::process(const MidiEvent* evts, int n,
                       const float* inL, const float* inR,
                       float* L, float* R, int frames) {
    (void)inL; (void)inR;
    const double dt = 1.0 / sr_;
    const double r2 = ratioValue(ratioIndex(norm_[1]));
    const double r3 = ratioValue(ratioIndex(norm_[2]));
    const double r4 = ratioValue(ratioIndex(norm_[3]));
    const double modDepth = norm_[4];
    const double modDecay = normToValue(specs_[5], norm_[5]);
    const double fb = norm_[6];
    const double tone = norm_[7];
    const double atk = normToValue(specs_[8], norm_[8]);
    const double dec = normToValue(specs_[9], norm_[9]);
    const double sus = norm_[10] * 0.01;
    const double rel = normToValue(specs_[11], norm_[11]);
    const double cutoff = 20.0 * std::pow(900.0, norm_[12]);
    const double reso = normToValue(specs_[13], norm_[13]);
    const double resoComp = 1.0 / (1.0 + 0.18 * std::max(0.0, reso - 1.0));
    const double envAmt = norm_[14];
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0) * resoComp;

    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = evts[e];
        if (ev.type == MidiEvent::NoteOn && ev.b > 0) {
            const int slot = allocVoice();
            Voice& v = voices_[static_cast<size_t>(slot)];
            const bool sameNote = (v.note == ev.a);
            v.active = true; v.note = ev.a;
            const double f = 440.0 * std::pow(2.0, (ev.a - 69) / 12.0);
            if (!sameNote) { for (int k = 0; k < 4; ++k) v.p[k] = 0.0; v.amp = 0.0; v.modEnv = 0.0; }
            v.inc[0] = f / sr_;
            v.inc[1] = f * r2 / sr_;
            v.inc[2] = f * r3 / sr_;
            v.inc[3] = f * r4 / sr_;
            v.cut = std::clamp(cutoff, 20.0, 0.42 * sr_);
            v.res = std::clamp(reso, 0.5, 8.5);
            v.lp.setLowpass(sr_, v.cut, v.res); if (!sameNote) v.lp.reset();
        } else if (ev.type == MidiEvent::NoteOff || (ev.type == MidiEvent::NoteOn && ev.b == 0)) {
            for (auto& v : voices_) if (v.active && v.note == ev.a) v.active = false;
        }
    }

    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);

    for (int i = 0; i < frames; ++i) {
        double s = 0.0;
        for (auto& v : voices_) {
            const bool gate = v.active;
            v.amp = adsr(v.amp, atk, dec, sus, rel, gate, dt);
            v.modEnv = adsr(v.modEnv, atk, modDecay, 0.0, rel, gate, dt);
            if (!gate && v.amp < 1e-4) { v.amp = 0.0; v.modEnv = 0.0; continue; }
            const double targetF = std::clamp(cutoff * std::pow(2.0, v.amp * envAmt * 4.0), 20.0, 0.42 * sr_);
            v.cut += (targetF - v.cut) * (1.0 - std::exp(-dt / 0.020));
            v.lp.setLowpass(sr_, v.cut, v.res);

            // Feedback: top modulator's previous output feeds its own phase.
            // In 3OP the top modulator is op3 (index 2); in 4OP it is op4 (index 3).
            const int top = (ops_ == 3) ? 2 : 3;
            const double fbPhase = v.p[0] + fb * v.modEnv * std::sin(2.0 * M_PI * v.p[top]);
            const double md = std::sin(2.0 * M_PI * v.p[top]) * modDepth * v.modEnv;
            const double m2 = std::sin(2.0 * M_PI * v.p[1]) * modDepth * v.modEnv;
            double carrier;
            if (ops_ == 3) {
                switch (algo_) {
                    case 0: {  // 3:SER  3->2->1
                        const double m2s = std::sin(2.0 * M_PI * v.p[1] + md) * modDepth;
                        carrier = std::sin(2.0 * M_PI * fbPhase + m2s);
                        break;
                    }
                    case 1: {  // 3:BRCH  (2+3)->1
                        carrier = std::sin(2.0 * M_PI * fbPhase + m2 + md);
                        break;
                    }
                    case 2: {  // 3:DUAL  (2->1)+3
                        carrier = std::sin(2.0 * M_PI * fbPhase + m2) + md;
                        break;
                    }
                    default: {  // 3:PAR  1+2+3 parallel carriers
                        carrier = std::sin(2.0 * M_PI * fbPhase) + m2 + md;
                        break;
                    }
                }
            } else {
                if (algo_ == 0) { const double m3 = std::sin(2.0 * M_PI * v.p[2] + md) * modDepth; const double m2 = std::sin(2.0 * M_PI * v.p[1] + m3) * modDepth; carrier = std::sin(2.0 * M_PI * fbPhase + m2); }
                else if (algo_ == 1) { const double m43 = md + std::sin(2.0 * M_PI * v.p[2]) * modDepth; carrier = std::sin(2.0 * M_PI * fbPhase + m43 * modDepth); }
                else if (algo_ == 2) { const double m32 = md + std::sin(2.0 * M_PI * v.p[1]) * modDepth; carrier = std::sin(2.0 * M_PI * fbPhase + m32); }
                else { carrier = std::sin(2.0 * M_PI * fbPhase + md + std::sin(2.0 * M_PI * v.p[1]) * modDepth + std::sin(2.0 * M_PI * v.p[2]) * modDepth); }
            }
            s += v.lp.process(carrier) * v.amp;
            for (int k = 0; k < 4; ++k) { v.p[k] += v.inc[k]; if (v.p[k] >= 1.0) v.p[k] -= 1.0; }
        }
        s *= vol * 0.3 * (0.6 + tone * 0.4);
        L[i] = static_cast<float>(s);
        R[i] = static_cast<float>(s);
    }
}

void FmModule::reset() {
    for (auto& v : voices_) { v.active = false; v.amp = 0.0; v.modEnv = 0.0; v.lp.reset(); }
}

}  // namespace expander