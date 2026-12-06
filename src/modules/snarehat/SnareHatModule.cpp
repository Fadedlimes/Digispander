#include "SnareHatModule.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

SnareHatModule::SnareHatModule() {
    static const char* const kModes[4] = {"606", "707", "808", "909"};
    static const char* const kVoices[5] = {"SNARE", "CL HAT", "OP HAT", "RIDE", "CRASH"};
    specs_ = {{
        {"MODE",    16, 0.0, 3.0, 2.0, false, WidgetHint::Choice, kModes, 4},
        {"VOICE",   17, 0.0, 4.0, 0.0, false, WidgetHint::Choice, kVoices, 5},
        {"TUNE",    18, -12.0, 12.0, 0.0, true, WidgetHint::Bipolar},
        {"DECAY",   19, 0.0, 1.0, 0.45, false, WidgetHint::Envelope},
        {"TONE",    20, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"SNAPPY",  21, 0.0, 1.0, 0.6, false, WidgetHint::Dial},
        {"ATTACK",  22, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"DRIVE",   23, 0.0, 1.0, 0.15, false, WidgetHint::Drive},
        {"COLOR",   24, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"HPF",     25, 20.0, 12000.0, 120.0, false, WidgetHint::Filter},
        {"LPF",     26, 800.0, 18000.0, 17000.0, false, WidgetHint::Filter},
        {"CRUSH",   27, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"CHOKE",   28, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"VEL SENS",29, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"PAN",     30, -1.0, 1.0, 0.0, true, WidgetHint::Bipolar},
        {"VOL",     31, -60.0, 0.0, -2.0, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i) norm_[i] = valueToNorm(specs_[i], specs_[i].def);
    mode_ = 2; voice_ = 0;
}

void SnareHatModule::recalcTone() {
    hpf_.setHighpass(sr_, normToValue(specs_[9], norm_[9]), 0.707);
    lpf_.setLowpass(sr_, normToValue(specs_[10], norm_[10]), 0.707);
    colorShelf_.setPeaking(sr_, 3000.0, (norm_[8] - 0.5) * 18.0, 1.0);
    toneDirty_ = false;
}

void SnareHatModule::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    sn606_.init(sr_, 0x606606u);
    hat606_.init(sr_, 0x606606u);
    sd808_.prepare(sr_);
    hat808_.prepare(sr_, SimpleX0X::Engine808_Hat::HatType::Closed);
    cym808_.prepare(sr_);
    sd909_.prepare(sr_);
    toneDirty_ = true;
    recalcTone();
    reset();
}

void SnareHatModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    switch (index) {
        case 0: mode_ = choiceIndex(specs_[0].numChoices, norm_[0]); break;
        case 1: voice_ = choiceIndex(specs_[1].numChoices, norm_[1]); break;
        case 8: case 9: case 10: toneDirty_ = true; break;
        default: break;
    }
}

void SnareHatModule::trigger() {
    const double decay = norm_[3];
    const double snappy = norm_[5];
    const double attack = norm_[6];
    const double color = norm_[8];
    active_ = true;
    choking_ = false;
    chokeEnv_ = 1.0;
    switch (mode_) {
        case 0:
        case 1:
            if (voice_ == 0) sn606_.trigger(0.2 + decay * 0.8, 1.0, snappy, 0.5 + color);
            else hat606_.trigger(voice_ == 2 ? SynthDrums606::kOpenHatSpec : SynthDrums606::kClosedHatSpec, decay, 1.0);
            break;
        case 2:
            if (voice_ == 0) sd808_.trigger(static_cast<float>(velGain_));
            else if (voice_ <= 2) hat808_.trigger(static_cast<float>(velGain_), voice_ == 2);
            else cym808_.trigger(static_cast<float>(velGain_), voice_ == 3);
            break;
        default:
            if (voice_ == 0) sd909_.trigger(static_cast<float>(velGain_));
            else if (voice_ <= 2) hat808_.trigger(static_cast<float>(velGain_), voice_ == 2);
            else cym808_.trigger(static_cast<float>(velGain_), voice_ == 3);
            break;
    }
    (void)attack;
}

void SnareHatModule::process(const MidiEvent* evts, int n, const float* inL, const float* inR,
                            float* L, float* R, int frames) {
    (void)inL; (void)inR;
    if (toneDirty_) recalcTone();
    const double dt = 1.0 / sr_;
    const double tune = normToValue(specs_[2], norm_[2]);
    const double decay = norm_[3];
    const double tone = norm_[4];
    const double snappy = norm_[5];
    const double attack = norm_[6];
    const double drive = 1.0 + normToValue(specs_[7], norm_[7]) * 4.0;
    const double crush = norm_[11];
    const double choke = norm_[12];
    const double velSens = norm_[13];
    const double pan = normToValue(specs_[14], norm_[14]);
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0);
    const double decayMs = 20.0 + decay * 980.0;
    const double gl = vol * std::sqrt(0.5 * (1.0 - pan));
    const double gr = vol * std::sqrt(0.5 * (1.0 + pan));
    const int bits = static_cast<int>(16.0 - crush * 14.0);
    const double levels = std::pow(2.0, bits - 1);
    const double decim = 1.0 + crush * 7.0;

    for (int e = 0; e < n; ++e) {
        if (evts[e].type == MidiEvent::NoteOn && evts[e].b > 0) {
            velGain_ = (1.0 - velSens) + velSens * (evts[e].b / 127.0);
            trigger();
        } else if (evts[e].type == MidiEvent::NoteOff && choke > 0.0) {
            choking_ = true;
        }
    }

    for (int i = 0; i < frames; ++i) {
        double s = 0.0;
        if (active_) {
            switch (mode_) {
                case 0:
                case 1:
                    s = (voice_ == 0) ? sn606_.process() : hat606_.process();
                    break;
                case 2:
                    if (voice_ == 0) s = sd808_.processSample(static_cast<float>(tune), static_cast<float>(attack), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snappy));
                    else if (voice_ <= 2) s = hat808_.processSample(static_cast<float>(tune), static_cast<float>(attack), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snappy), voice_ == 2);
                    else s = cym808_.processSample(static_cast<float>(tune), static_cast<float>(attack), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snappy), voice_ == 3);
                    break;
                default:
                    if (voice_ == 0) s = sd909_.processSample(static_cast<float>(tune), static_cast<float>(attack), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snappy));
                    else if (voice_ <= 2) s = hat808_.processSample(static_cast<float>(tune), static_cast<float>(attack), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snappy), voice_ == 2);
                    else s = cym808_.processSample(static_cast<float>(tune), static_cast<float>(attack), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snappy), voice_ == 3);
                    break;
            }
            s = colorShelf_.process(s);
            s = lpf_.process(hpf_.process(s));
            if (crush > 0.0) {
                decimHold_ += decim;
                if (decimHold_ >= 1.0) { decimHold_ = 0.0; heldSample_ = s; }
                s = heldSample_;
                s = std::round(s * levels) / levels;
            }
            if (choking_) {
                chokeEnv_ *= std::exp(-dt / (0.001 * (2.0 + (1.0 - choke) * 50.0)));
                s *= chokeEnv_;
                if (chokeEnv_ < 1e-4) { active_ = false; choking_ = false; }
            }
            s = std::tanh(s * drive);
        }
        L[i] = static_cast<float>(s * gl);
        R[i] = static_cast<float>(s * gr);
    }
}

void SnareHatModule::reset() {
    active_ = false;
    choking_ = false;
    chokeEnv_ = 1.0;
    decimHold_ = heldSample_ = 0.0;
    sn606_.stop(); hat606_.stop();
    sd808_.reset(); hat808_.reset(); cym808_.reset();
    sd909_.reset();
    hpf_.reset(); lpf_.reset(); colorShelf_.reset();
}

}  // namespace expander