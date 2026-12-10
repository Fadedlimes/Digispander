#include "PdModule.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif



#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

PdModule::PdModule() {
    // Authentic Casio CZ phase distortion: two lines (Page A waveform/DCW
    // controls) through a wide-open-by-default stereo-perceived filter on
    // Page B. Strict 8x2 layout, numConfigParams() == 0 (base default).
    static const char* const kWaves[8] = {"SAW", "SQR", "PULSE", "DBL-SIN",
                                          "HLF-SIN", "RES-SAW", "RES-TRI", "RES-TRP"};
    specs_ = {{
        {"DCW AMT",  16, 0.0, 1.0, 0.35, false, WidgetHint::Dial},
        {"WAVE 1",   17, 0.0, 7.0, 0.0, false, WidgetHint::PdCurve, kWaves, 8},
        {"WAVE 2",   18, 0.0, 7.0, 5.0, false, WidgetHint::PdCurve, kWaves, 8},
        {"DCW ENV",  19, -1.0, 1.0, 0.55, true, WidgetHint::Bipolar},
        {"DCW DEC",  20, 5.0, 3000.0, 280.0, false, WidgetHint::Envelope},
        {"DETUNE",   21, 0.0, 1.0, 0.15, false, WidgetHint::Dial},
        {"RING/MIX", 22, 0.0, 1.0, 0.25, false, WidgetHint::Dial},
        {"OCTAVE",   23, -2.0, 2.0, 0.0, true, WidgetHint::Bipolar},
        {"ATK",      24, 0.5, 500.0, 5.0, false, WidgetHint::Envelope},
        {"DEC",      25, 5.0, 2000.0, 300.0, false, WidgetHint::Envelope},
        {"SUS",      26, 0.0, 100.0, 70.0, false, WidgetHint::Envelope},
        {"REL",      27, 5.0, 3000.0, 400.0, false, WidgetHint::Envelope},
        {"CUTOFF",   28, 20.0, 18000.0, 18000.0, false, WidgetHint::Filter},
        {"RESO",     29, 0.5, 8.5, 0.707, false, WidgetHint::Filter},
        {"WIDTH",    30, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"VOL",      31, -60.0, 0.0, 0.0, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    wave1_ = 0;
    wave2_ = 5;
}

void PdModule::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    for (auto& v : voices_) { v.lp.setLowpass(sr_, 18000.0, 0.707); v.lp.reset(); }
    chorusBuf_.fill(0.0f);
    chorusWrite_ = 0;
    chorusPhase_ = 0.0;
}

void PdModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 1) wave1_ = choiceIndex(8, norm_[1]);
    if (index == 2) wave2_ = choiceIndex(8, norm_[2]);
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

double PdModule::czSample(double p, int type, double dcw) const {
    const double d = std::clamp(dcw, 0.0, 1.0);
    const double P = 2.0 * M_PI;
    switch (type) {
        case 1: {  // SQR: piecewise phase warp into cosine
            const double wp = p + d * (std::min(2.0 * p, 0.5) + 2.0 * std::max(p - 0.75, 0.0) - p);
            return -std::cos(P * wp);
        }
        case 2: {  // PULSE: warp toward a pulse-width phase trajectory
            const double pw = 0.1 + d * 0.8;
            const double q = (p < pw) ? (p / pw) * 0.5 : 0.5 + (p - pw) * (0.5 / (1.0 - pw));
            const double wp = p + d * (q - p);
            return -std::cos(P * wp);
        }
        case 3: {  // DBL-SIN: fundamental -> double-frequency sine
            return -std::cos(P * p * (1.0 + d));
        }
        case 4: {  // HLF-SIN: zero-mean cosine burst in the first half-cycle
            const double q = (p < 0.5) ? 2.0 * p : 0.0;
            const double wp = p + d * (q - p);
            double s = -std::cos(P * wp);
            if (p >= 0.5) s *= (1.0 - d);
            return s;
        }
        case 5:
        case 6:
        case 7: {  // Resonant windowed carriers (RES-SAW / RES-TRI / RES-TRP)
            const double car = -std::cos(P * p * (1.0 + 11.0 * d));
            double winRaw;
            if (type == 5) winRaw = 1.0 - p;                                  // saw window
            else if (type == 6) winRaw = 1.0 - std::fabs(2.0 * p - 1.0);      // triangle window
            else winRaw = std::clamp(std::min(p / 0.25, (1.0 - p) / 0.25), 0.0, 1.0);  // trapezoid
            const double win = (1.0 - d) + d * winRaw;  // dcw=0 -> pure sine
            return car * win;
        }
        default: {  // SAW (type 0): piecewise phase warp into cosine
            const double wp = p + d * (std::min(2.0 * p, 0.5) + 0.6666667 * std::max(p - 0.25, 0.0) - p);
            return -std::cos(P * wp);
        }
    }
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
    const double dcwAmt = norm_[0];
    const double dcwEnvAmt = normToValue(specs_[3], norm_[3]);
    const double dcwDec = normToValue(specs_[4], norm_[4]);
    const double detune = normToValue(specs_[5], norm_[5]);
    const double ringMix = norm_[6];
    const double octave = normToValue(specs_[7], norm_[7]);
    const double atk = normToValue(specs_[8], norm_[8]);
    const double dec = normToValue(specs_[9], norm_[9]);
    const double sus = norm_[10] * 0.01;
    const double rel = normToValue(specs_[11], norm_[11]);
    const double cutoff = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    const double reso = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
    const double resoComp = 1.0 / (1.0 + 0.18 * std::max(0.0, reso - 1.0));
    const double width = norm_[14];
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0) * resoComp;
    const double kDc = 1.0 - std::exp(-(2.0 * M_PI * 5.0) / sr_);  // ~5 Hz DC blocker
    const double ca = 1.0 - std::exp(-dt / (0.001 * std::max(atk, 2.5)));
    const double cdcw = 1.0 - std::exp(-dt / (0.001 * std::max(dcwDec, 0.1)));

    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = evts[e];
        if (ev.type == MidiEvent::NoteOn && ev.b > 0) {
            const int slot = allocVoice();
            Voice& v = voices_[static_cast<size_t>(slot)];
            const bool sameNote = (v.note == ev.a);
            v.active = true; v.note = ev.a;
            const double f = 440.0 * std::pow(2.0, (ev.a - 69) / 12.0 + octave);
            if (!sameNote) { v.p1 = 0.0; v.p2 = 0.0; v.amp = 0.0; v.dcwEnv = 0.0; v.dcEst = 0.0; }
            v.dcwPeak = false;  // (re)attack the DCW timbre envelope
            v.i1 = f / sr_;
            v.i2 = f * std::pow(2.0, detune * 0.03) / sr_;
            v.cut = std::clamp(cutoff, 20.0, 0.42 * sr_);
            v.res = std::clamp(reso, 0.5, 8.5);
            v.lp.setLowpass(sr_, v.cut, v.res);
            if (!sameNote) v.lp.reset();
        } else if (ev.type == MidiEvent::NoteOff || (ev.type == MidiEvent::NoteOn && ev.b == 0)) {
            for (auto& v : voices_) if (v.active && v.note == ev.a) v.active = false;
        }
    }

    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);
    const double kSmooth = 1.0 - std::exp(-dt / 0.020);

    for (int i = 0; i < frames; ++i) {
        double acc = 0.0;  // centered voice sum (WIDTH chorus is post-sum)
        for (auto& v : voices_) {
            const bool gate = v.active;
            v.amp = adsr(v.amp, atk, dec, sus, rel, gate, dt);
            // DCW timbre envelope: attack to 1, then decay toward 0 (DCW DEC).
            if (gate && !v.dcwPeak) {
                v.dcwEnv += (1.0 - v.dcwEnv) * ca;
                if (v.dcwEnv > 0.99) { v.dcwEnv = 1.0; v.dcwPeak = true; }
            } else {
                v.dcwEnv += (0.0 - v.dcwEnv) * cdcw;
            }
            if (!gate && v.amp < 1e-4) { v.amp = 0.0; v.dcwEnv = 0.0; v.dcwPeak = false; continue; }
            const double effDcw = std::clamp(dcwAmt + dcwEnvAmt * v.dcwEnv, 0.0, 1.0);
            v.p1 += v.i1; if (v.p1 >= 1.0) v.p1 -= 1.0;
            v.p2 += v.i2; if (v.p2 >= 1.0) v.p2 -= 1.0;
            const double l1 = czSample(v.p1, wave1_, effDcw);
            const double l2 = czSample(v.p2, wave2_, effDcw);
            const double blend = (l1 + l2) * 0.5;
            double mono;
            if (ringMix <= 0.5) {  // Line 1 -> Line 1+Line 2 blend
                const double t = ringMix * 2.0;
                mono = l1 * (1.0 - t) + blend * t;
            } else {  // crossfade into CZ ring modulation (Line 1 * Line 2)
                const double t = (ringMix - 0.5) * 2.0;
                mono = blend * (1.0 - t) + (l1 * l2) * 1.4 * t;
            }
            v.dcEst += (mono - v.dcEst) * kDc;  // remove DC bias (bursts/ring)
            mono -= v.dcEst;
            v.cut += (cutoff - v.cut) * kSmooth;
            v.res += (reso - v.res) * kSmooth;
            v.lp.setLowpass(sr_, v.cut, v.res);
            acc += v.lp.process(mono) * v.amp;
        }
        // WIDTH: fixed-buffer stereo chorus on the centered sum. Buffer is
        // written every sample (primed even at width 0); wet taps use a
        // 7 ms base delay +/- 2.5 ms depth from a 0.45 Hz sine LFO, inverted
        // (180 deg) between L/R, linearly interpolated. width=0 is pure dry
        // (bit-identical L/R); width=1 is fully wet.
        chorusBuf_[static_cast<size_t>(chorusWrite_)] = static_cast<float>(acc);
        const double baseDelay = 0.007 * sr_;
        const double depth = 0.0025 * sr_;
        const double chlfo = std::sin(2.0 * M_PI * chorusPhase_);
        chorusPhase_ += 0.45 / sr_;
        if (chorusPhase_ >= 1.0) chorusPhase_ -= 1.0;
        auto tapAt = [&](double delaySamples) {
            double rp = static_cast<double>(chorusWrite_) - delaySamples;
            rp -= std::floor(rp / static_cast<double>(kChorusSize)) * static_cast<double>(kChorusSize);
            const int i0 = static_cast<int>(rp);
            const double frac = rp - static_cast<double>(i0);
            const int i1 = (i0 + 1) & (kChorusSize - 1);
            return static_cast<double>(chorusBuf_[static_cast<size_t>(i0)]) * (1.0 - frac) +
                   static_cast<double>(chorusBuf_[static_cast<size_t>(i1)]) * frac;
        };
        const double wetL = tapAt(baseDelay + depth * chlfo);
        const double wetR = tapAt(baseDelay - depth * chlfo);
        chorusWrite_ = (chorusWrite_ + 1) & (kChorusSize - 1);
        const double outL = acc * (1.0 - width) + wetL * width;
        const double outR = acc * (1.0 - width) + wetR * width;
        L[i] = static_cast<float>(std::tanh(outL * 0.45) * vol * 0.45);
        R[i] = static_cast<float>(std::tanh(outR * 0.45) * vol * 0.45);
    }
}

void PdModule::reset() {
    for (auto& v : voices_) { v.active = false; v.amp = 0.0; v.dcwEnv = 0.0; v.dcwPeak = false; v.dcEst = 0.0; v.lp.reset(); }
    chorusBuf_.fill(0.0f);
    chorusWrite_ = 0;
    chorusPhase_ = 0.0;
}

}  // namespace expander
