#include "Tb303Module.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

Tb303Module::Tb303Module() {
    specs_ = {{
        {"Waveform", 16, 0.0, 1.0, 0.0, false, WidgetHint::Waveform2},
        {"Tuning", 17, 400.0, 480.0, 440.0, false, WidgetHint::Bipolar},
        {"Cutoff", 18, 20.0, 18000.0, 800.0, false, WidgetHint::Filter},
        {"Resonance", 19, 0.0, 100.0, 20.0, false, WidgetHint::Filter},
        {"EnvMod", 20, 0.0, 100.0, 50.0, false, WidgetHint::Dial},
        {"Decay", 21, 30.0, 3000.0, 300.0, false, WidgetHint::Envelope},
        {"Accent", 22, 0.0, 100.0, 0.0, false, WidgetHint::Dial},
        {"SlideTime", 23, 10.0, 400.0, 60.0, false, WidgetHint::Dial},
        // Page B slots 0..3 = ATK -> DEC -> SUS -> REL (CC 78..81), VOL in slot 7 (CC 85).
        {"NormalAttack", 24, 0.3, 30.0, 3.0, false, WidgetHint::Envelope},
        {"AmpDecay", 25, 16.0, 3000.0, 500.0, false, WidgetHint::Envelope},
        {"AmpSustain", 26, -60.0, 0.0, 0.0, false, WidgetHint::Envelope},
        {"AmpRelease", 27, 10.0, 2000.0, 100.0, false, WidgetHint::Envelope},
        {"AccentDecay", 28, 30.0, 3000.0, 200.0, false, WidgetHint::Envelope},
        {"AccentAttack", 29, 0.3, 30.0, 3.0, false, WidgetHint::Envelope},
        {"PreFilterHP", 30, 20.0, 2000.0, 20.0, false, WidgetHint::Filter},
        {"Volume", 31, -60.0, 0.0, 0.0, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i) {
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)],
                                                    specs_[static_cast<size_t>(i)].def);
    }
}

void Tb303Module::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    synth_.setSampleRate(sampleRate);
    cutTarget_ = std::clamp(20.0 * std::pow(900.0, norm_[2]), 20.0, 0.42 * sr_);
    cutSmooth_ = cutTarget_;
    resTarget_ = std::clamp(normToValue(specs_[3], norm_[3]), 0.0, 100.0);
    resSmooth_ = resTarget_;
    synth_.setCutoff(cutSmooth_);
    synth_.setResonance(resSmooth_);
    firstBlock_ = true;
    for (int i = 0; i < 16; ++i) {
        setParam(i, norm_[static_cast<size_t>(i)]);
    }
}

void Tb303Module::setParam(int index, double norm) {
    if (index < 0 || index >= 16) {
        return;
    }
    norm = std::clamp(norm, 0.0, 1.0);
    norm_[static_cast<size_t>(index)] = norm;
    const ParamSpec& p = specs_[static_cast<size_t>(index)];
    double v = normToValue(p, norm);
    if (index == 2) v = 20.0 * std::pow(900.0, norm);          // Cutoff log 20..18000
    if (index == 2) v = std::clamp(v, 20.0, 0.42 * sr_);
    if (index == 3) v = std::clamp(v, 0.0, 100.0);            // Resonance
    if (index == 14) v = std::clamp(v, 20.0, 0.42 * sr_);     // PreFilterHP
    switch (index) {
        case 0: synth_.setWaveform(v); break;
        case 1: synth_.setTuning(v); break;
        case 2: cutTarget_ = v; break;
        case 3: resTarget_ = v; break;
        case 4: synth_.setEnvMod(v); break;
        case 5: synth_.setDecay(v); break;
        case 6: synth_.setAccent(v); break;
        case 7: synth_.setSlideTime(v); break;
        case 8: synth_.setNormalAttack(v); break;
        case 9: synth_.setAmpDecay(v); break;
        case 10: synth_.setAmpSustain(v); break;
        case 11: synth_.setAmpRelease(v); break;
        case 12: synth_.setAccentDecay(v); break;
        case 13: synth_.setAccentAttack(v); break;
        case 14: synth_.setPreFilterHighpass(v); break;
        case 15: synth_.setVolume(v); break;
        default: break;
    }
}

void Tb303Module::process(const MidiEvent* evts, int n,
                          const float* inL, const float* inR,
                          float* L, float* R, int frames) {
    (void)inL;
    (void)inR;
    for (int e = 0; e < n; ++e) {
        const MidiEvent& ev = evts[e];
        switch (ev.type) {
            case MidiEvent::NoteOn:
                synth_.noteOn(ev.a, ev.b, 0.0);
                break;
            case MidiEvent::NoteOff:
                synth_.noteOn(ev.a, 0, 0.0);
                break;
            case MidiEvent::PitchBend:
                synth_.setPitchBend(ev.value);
                break;
            default:
                break;
        }
    }
    const double kSmooth = 1.0 - std::exp(-(1.0 / sr_) / 0.006);
    for (int i = 0; i < frames; ++i) {
        if (firstBlock_) {
            cutSmooth_ = cutTarget_;
            resSmooth_ = resTarget_;
            firstBlock_ = false;
        } else {
            cutSmooth_ += (cutTarget_ - cutSmooth_) * kSmooth;
            resSmooth_ += (resTarget_ - resSmooth_) * kSmooth;
        }
        if (std::fabs(cutSmooth_ - cutTarget_) > 1e-3 || std::fabs(resSmooth_ - resTarget_) > 1e-4 || i == 0) {
            synth_.setCutoff(cutSmooth_);
            synth_.setResonance(resSmooth_);
        }
        const double ss = synth_.getSample();
        if (!std::isfinite(ss)) {
            synth_.allNotesOff();
            L[i] = 0.0f;
            R[i] = 0.0f;
        } else {
            L[i] = static_cast<float>(ss);
            R[i] = static_cast<float>(ss);
        }
    }
}

void Tb303Module::reset() {
    synth_.allNotesOff();
    cutTarget_ = std::clamp(20.0 * std::pow(900.0, norm_[2]), 20.0, 0.42 * sr_);
    cutSmooth_ = cutTarget_;
    resTarget_ = std::clamp(normToValue(specs_[3], norm_[3]), 0.0, 100.0);
    resSmooth_ = resTarget_;
    synth_.setCutoff(cutSmooth_);
    synth_.setResonance(resSmooth_);
    firstBlock_ = true;
}

}  // namespace expander