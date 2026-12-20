#include "SuperWaveModule.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif





#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

namespace {
// JP-8000 asymmetric detune ratios (Adam Szabó).
constexpr double kDetune[7] = {-0.11002, -0.06288, -0.01952, 0.0, 0.01991, 0.06217, 0.10745};
constexpr double kPan[7] = {-1.0, -0.75, -0.45, 0.0, 0.45, 0.75, 1.0};
}  // namespace

SuperWaveModule::SuperWaveModule() {
    specs_ = {{
        {"WAVE",    16, 0.0, 2.0, 0.0, false, WidgetHint::StackWave},
        {"VOICES",  17, 0.0, 1.0, 1.0, false, WidgetHint::Dial},
        {"DETUNE",  18, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"STEREO",  19, 0.0, 1.0, 0.7, false, WidgetHint::Dial},
        {"CUTOFF",  20, 20.0, 18000.0, 8000.0, false, WidgetHint::Filter},
        {"RESO",    21, 0.5, 8.5, 1.5, false, WidgetHint::Filter},
        {"ENVMOD",  22, 0.0, 100.0, 30.0, false, WidgetHint::Envelope},
        {"DRIFT",   23, 0.0, 1.0, 0.15, false, WidgetHint::Dial},
        {"ATK",     24, 0.5, 500.0, 8.0, false, WidgetHint::Envelope},
        {"DEC",     25, 5.0, 2000.0, 300.0, false, WidgetHint::Envelope},
        {"SUS",     26, 0.0, 100.0, 75.0, false, WidgetHint::Envelope},
        {"REL",     27, 5.0, 3000.0, 400.0, false, WidgetHint::Envelope},
        {"MIX",     28, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"WIDTH",   29, 0.0, 1.0, 0.6, false, WidgetHint::Dial},
        {"DRIVE",   30, 0.0, 1.0, 0.0, false, WidgetHint::Drive},
        {"VOL",     31, -60.0, 0.0, -3.7, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    wave_ = 0.0;
    voiceCount_ = 7.0;
}

void SuperWaveModule::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    for (auto& v : voices_) {
        v.lpL.setLowpass(sr_, 8000.0, 1.5);
        v.lpR.setLowpass(sr_, 8000.0, 1.5);
        // HP strips sub-fundamental intermod mud without cutting the fundamental.
        v.hpL.setHighpass(sr_, std::clamp(0.85 * 440.0, 20.0, 0.42 * sr_), 0.707);
        v.hpR.setHighpass(sr_, std::clamp(0.85 * 440.0, 20.0, 0.42 * sr_), 0.707);
        v.lpL.reset();
        v.lpR.reset();
        v.hpL.reset();
        v.hpR.reset();
        v.driftPhase.fill(0.0);
    }
}

void SuperWaveModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 0) wave_ = norm_[0] * 2.0;
    if (index == 1) voiceCount_ = 1.0 + norm_[1] * 6.0;  // 1..7 continuous
}

double SuperWaveModule::adsr(double& env, double a, double d, double s, double r, bool gate, double dt) {
    a = std::max(a, 2.5);
    const double ca = 1.0 - std::exp(-dt / (0.001 * a));
    const double cd = 1.0 - std::exp(-dt / (0.001 * d));
    const double cr = 1.0 - std::exp(-dt / (0.001 * r));
    if (gate) { if (env < 1.0) { env += (1.0 - env) * ca; if (env > 0.99) env = 1.0; } else env += (s - env) * cd; }
    else env += (0.0 - env) * cr;
    return env;
}

double SuperWaveModule::polyblep(double t, double dt) const {
    if (t < dt) { const double x = t / dt; return x + x - x * x - 1.0; }
    if (t > 1.0 - dt) { const double x = (t - 1.0) / dt; return x * x + x + x + 1.0; }
    return 0.0;
}

// Bandlimited saw / pulse-width square / warm triangle, equal-power morphed.
//   wave == 0 : crisp polyBLEP saw
//   wave == 1 : polyBLEP square with per-voice pulse-width spread (pw)
//   wave == 2 : warm triangle (tanh soft saturation)
// pw is the duty cycle (0..1) used only for the square wave.
double SuperWaveModule::oscSample(double phase, double inc, double wave, double pw) const {
    // Saw: 2nd-order polyBLEP, DC-free.
    const double saw = 2.0 * phase - 1.0 - polyblep(phase, inc);

    // Square: 2-edge polyBLEP with arbitrary pulse width pw.
    double pos = phase - pw;
    while (pos < 0.0) pos += 1.0;
    while (pos >= 1.0) pos -= 1.0;
    double sqr = (pos < 0.5) ? 1.0 : -1.0;
    sqr += polyblep(pos, inc);                              // rising edge at pw
    double pos2 = pos - 0.5;
    while (pos2 < 0.0) pos2 += 1.0;
    while (pos2 >= 1.0) pos2 -= 1.0;
    sqr -= polyblep(pos2, inc);                             // falling edge at pw + 0.5

    // Triangle: warm, odd-harmonic-rich, soft-saturated for lush stacks.
    double tri = (phase < 0.5) ? (4.0 * phase - 1.0) : (3.0 - 4.0 * phase);
    tri = std::tanh(tri * 1.35) / std::tanh(1.35);

    // Equal-power crossfade between adjacent waveforms (RMS-balanced morph).
    if (wave < 1.0) {
        const double th = wave * (M_PI / 2.0);
        return saw * std::cos(th) + sqr * std::sin(th);
    }
    const double th = (wave - 1.0) * (M_PI / 2.0);
    return sqr * std::cos(th) + tri * std::sin(th);
}

int SuperWaveModule::allocVoice() {
    for (int i = 0; i < 8; ++i)
        if (!voices_[static_cast<size_t>(i)].active && voices_[static_cast<size_t>(i)].amp < 1e-4) return i;
    int best = -1; double q = 2.0;
    for (int i = 0; i < 8; ++i) { const Voice& v = voices_[static_cast<size_t>(i)]; if (!v.active && v.amp < q) { q = v.amp; best = i; } }
    if (best >= 0) return best;
    best = 0; q = 2.0;
    for (int i = 0; i < 8; ++i) if (voices_[static_cast<size_t>(i)].amp < q) { q = voices_[static_cast<size_t>(i)].amp; best = i; }
    return best;
}

void SuperWaveModule::process(const MidiEvent* evts, int n,
                              const float* inL, const float* inR,
                              float* L, float* R, int frames) {
    (void)inL; (void)inR;
    const double dt = 1.0 / sr_;
    const double detune = norm_[2];
    const double stereo = norm_[3];
    const double cutoff = 20.0 * std::pow(900.0, norm_[4]);
    const double reso = normToValue(specs_[5], norm_[5]);
    const double resoComp = 1.0 / (1.0 + 0.18 * std::max(0.0, reso - 1.0));
    const double envAmt = norm_[6];  // ENVMOD 0..1 (scales filter env in octaves)
    const double drift = norm_[7];
    const double atk = normToValue(specs_[8], norm_[8]);
    const double dec = normToValue(specs_[9], norm_[9]);
    const double sus = norm_[10] * 0.01;
    const double rel = normToValue(specs_[11], norm_[11]);
    const double mix = norm_[12];
    const double width = norm_[13];
    const double drive = 1.0 + norm_[14] * 3.0;
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0) * resoComp;

    // Szabó nonlinear detune: subtle low, steep past ~60-90%.
    const double spreadCurve = std::pow(detune, 1.7);
    // Continuous voice-pair fades (zero dead space).
    const double p1 = std::clamp((voiceCount_ - 1.0) / 2.0, 0.0, 1.0);
    const double p2 = std::clamp((voiceCount_ - 3.0) / 2.0, 0.0, 1.0);
    const double p3 = std::clamp((voiceCount_ - 5.0) / 2.0, 0.0, 1.0);
    const double wgt[7] = {p1, p2, p3, 1.0, p3, p2, p1};

    // MIX: center-vs-side oscillator balance. Center (k==3) anchored, sides bloom with mix.
    const double centerGain = 1.0 - 0.45 * mix;
    const double sideGain = mix;

    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = evts[e];
        if (ev.type == MidiEvent::NoteOn && ev.b > 0) {
            const int slot = allocVoice();
            Voice& v = voices_[static_cast<size_t>(slot)];
            const bool sameNote = (v.note == ev.a);
            v.active = true; v.note = ev.a;
            const double f = 440.0 * std::pow(2.0, (ev.a - 69) / 12.0);
            v.inc = f / sr_;
            if (!sameNote) {
                v.amp = 0.0; v.flt = 0.0;
                for (int k = 0; k < 7; ++k) {
                    const double r = static_cast<double>(k) * 0.6180339 + ev.a * 0.0137;
                    v.phase[static_cast<size_t>(k)] = r - std::floor(r);
                    v.driftInc[static_cast<size_t>(k)] = (0.07 + 0.13 * ((k * 0.37) - std::floor(k * 0.37))) / sr_;
                    v.driftPhase[static_cast<size_t>(k)] = r;  // staggered irrational offset
                }
            }
            v.cut = std::clamp(cutoff, 20.0, 0.42 * sr_);
            v.res = std::clamp(reso, 0.5, 8.5);
            v.lpL.setLowpass(sr_, v.cut, v.res);
            v.lpR.setLowpass(sr_, v.cut, v.res);
            if (!sameNote) {
                v.lpL.reset(); v.lpR.reset();
                v.hpL.setHighpass(sr_, std::clamp(0.85 * f, 20.0, 0.42 * sr_), 0.707);
                v.hpR.setHighpass(sr_, std::clamp(0.85 * f, 20.0, 0.42 * sr_), 0.707);
                v.hpL.reset(); v.hpR.reset();
            }
        } else if (ev.type == MidiEvent::NoteOff || (ev.type == MidiEvent::NoteOn && ev.b == 0)) {
            for (auto& v : voices_) if (v.active && v.note == ev.a) v.active = false;
        }
    }

    std::fill(L, L + frames, 0.0f);
    std::fill(R, R + frames, 0.0f);

    for (int i = 0; i < frames; ++i) {
        double l = 0.0, r = 0.0;
        for (auto& v : voices_) {
            const bool gate = v.active;
            v.amp = adsr(v.amp, atk, dec, sus, rel, gate, dt);
            v.flt = adsr(v.flt, atk, dec, sus, rel, gate, dt);
            if (!gate && v.amp < 1e-4) { v.amp = 0.0; v.flt = 0.0; continue; }

            // Per-oscillator drift LFO: phase wraps [0,1), sin drives cents.
            for (int k = 0; k < 7; ++k) {
                v.driftPhase[static_cast<size_t>(k)] += v.driftInc[static_cast<size_t>(k)];
                if (v.driftPhase[static_cast<size_t>(k)] >= 1.0) v.driftPhase[static_cast<size_t>(k)] -= 1.0;
            }

            const double targetF = std::clamp(cutoff * std::pow(2.0, v.flt * envAmt * 4.0), 20.0, 0.42 * sr_);
            v.cut += (targetF - v.cut) * (1.0 - std::exp(-dt / 0.020));
            v.lpL.setLowpass(sr_, v.cut, v.res);
            v.lpR.setLowpass(sr_, v.cut, v.res);

            // Energy weight per oscillator (center vs side), then normalize once.
            double sumW = 0.0;
            for (int k = 0; k < 7; ++k) {
                const double w = wgt[k];
                if (w <= 0.0) continue;
                const double mf = (k == 3) ? centerGain : sideGain;
                sumW += (w * mf) * (w * mf);
            }
            const double ng = 1.0 / std::sqrt(std::max(sumW, 1e-9));

            double vl = 0.0, vr = 0.0;
            for (int k = 0; k < 7; ++k) {
                const double w = wgt[k];
                if (w <= 0.0) continue;
                const double mf = (k == 3) ? centerGain : sideGain;
                // Audible drift LFO (irrational rate) up to +/-15 cents.
                const double driftCents = drift * 15.0 * std::sin(2.0 * M_PI * v.driftPhase[static_cast<size_t>(k)]);
                const double cents = kDetune[k] * 600.0 * spreadCurve + driftCents;
                const double ratio = std::pow(2.0, cents / 1200.0);
                double& ph = v.phase[static_cast<size_t>(k)];
                ph += v.inc * ratio;
                if (ph >= 1.0) ph -= 1.0;
                // Per-osc pulse-width spread across the 7 unison voices.
                const double pw = 0.5 + (static_cast<double>(k) - 3.0) * 0.032 * (0.25 + 0.75 * detune);
                const double s = oscSample(ph, v.inc * ratio, wave_, pw) * w * mf;
                const double pan = kPan[k] * stereo;
                vl += s * std::sqrt(0.5 * (1.0 - pan));
                vr += s * std::sqrt(0.5 * (1.0 + pan));
            }
            vl *= ng * v.amp;
            vr *= ng * v.amp;
            l += v.hpL.process(v.lpL.process(vl));
            r += v.hpR.process(v.lpR.process(vr));
        }
        // Single voice-count normalization (removed the second /sqrt(voiceCount_)).
        const double norm = vol * 0.3;
        l = std::tanh(l * drive) * norm;
        r = std::tanh(r * drive) * norm;
        const double mid = 0.5 * (l + r);
        const double side = 0.5 * (l - r) * (width * 1.6);
        L[i] = static_cast<float>(mid + side);
        R[i] = static_cast<float>(mid - side);
    }
}

void SuperWaveModule::reset() {
    for (auto& v : voices_) {
        v.active = false; v.amp = 0.0; v.flt = 0.0; v.phase.fill(0.0);
        v.driftInc.fill(0.0); v.driftPhase.fill(0.0);
        v.lpL.reset(); v.lpR.reset(); v.hpL.reset(); v.hpR.reset();
    }
}

}  // namespace expander
