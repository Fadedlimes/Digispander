#include "Drum1Module.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

namespace {
// Per (mode,voice) makeup so every one of the 24 combos sits at an audible,
// consistent level after the shared tanh/accent/pan/vol output stage.
// Order: KICK, SNARE, HAT, RIDE, TOM, CRASH.
constexpr double kMakeup[4][6] = {
    {1.0, 1.35, 3.4, 2.2, 2.4, 2.0},  // 606
    {1.0, 1.35, 3.4, 2.2, 2.4, 2.0},  // 707
    {1.0, 1.25, 5.5, 3.4, 3.0, 3.4},  // 808
    {1.0, 1.0, 8.0, 6.0, 1.0, 7.0},   // 909
};
}  // namespace

Drum1Module::Drum1Module() {
    static const char* const kModes[4] = {"606", "707", "808", "909"};
    static const char* const kVoices[6] = {"KICK", "SNARE", "HAT", "RIDE", "TOM", "CRASH"};
    specs_ = {{
        {"MODE",    16, 0.0, 3.0, 2.0, false, WidgetHint::Choice, kModes, 4},
        {"VOICE",   17, 0.0, 5.0, 0.0, false, WidgetHint::Choice, kVoices, 6},
        {"TUNE",    18, -12.0, 12.0, 0.0, true, WidgetHint::Bipolar},
        {"DECAY",   19, 0.0, 1.0, 0.5, false, WidgetHint::Envelope},
        {"TONE",    20, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"SNAP",    21, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"NOISE",   22, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"DRIVE",   23, 0.0, 1.0, 0.0, false, WidgetHint::Drive},
        {"P.DECAY", 24, 0.0, 1.0, 0.5, false, WidgetHint::Envelope},
        {"HPF",     25, 20.0, 2000.0, 20.0, false, WidgetHint::Filter},
        {"METAL",   26, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"CLICK",   27, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"ACCENT",  28, 0.0, 1.0, 0.0, false, WidgetHint::Dial},
        {"VEL SENS",29, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"PAN",     30, -1.0, 1.0, 0.0, true, WidgetHint::Bipolar},
        {"VOL",     31, -60.0, 0.0, -2.5, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    mode_ = 2; voice_ = 0;
}

void Drum1Module::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = sampleRate;
    const uint32_t seed = 0x606606u;
    bd606_.init(sr_, seed);
    sn606_.init(sr_, seed);
    hat606_.init(sr_, seed);
    tom606_.init(sr_, seed);
    bd808_.prepare(sr_);
    sd808_.prepare(sr_);
    hat808_.prepare(sr_);
    cym808_.prepare(sr_);
    tom808_.prepare(sr_, SimpleX0X::Engine808_Tom::TomModel::Mid);
    bd909_.prepare(sr_);
    sd909_.prepare(sr_);
    tom909_.prepare(sr_, SimpleX0X::Engine909_Tom::TomModel::Low);
    lpf909_.setLowpass(sr_, 12500.0, 0.7);
    hp909_.setHighpass(sr_, 7000.0, 0.7);
    lpf909_.reset();
    hp909_.reset();
    reset();
}

void Drum1Module::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 0) { mode_ = choiceQuantize("Mode", norm_[0]); reset(); }
    if (index == 1) { voice_ = choiceQuantize("Voice", norm_[1]); reset(); }
}

void Drum1Module::trigger() {
    const double t = normToValue(specs_[2], norm_[2]);
    const double decay = normToValue(specs_[3], norm_[3]);
    const double noiseAmt = norm_[6];
    const float vel = 0.7f + 0.3f * static_cast<float>(norm_[15]);
    active_ = true;
    switch (mode_) {
        case 0:  // 606
        case 1:  // 707 (Simple606 voices, tuned)
            switch (voice_) {
                case 0: bd606_.trigger(0.6f, 0.3f + decay * 0.7f, t, 0.0f); break;
                case 1: sn606_.trigger(0.2f + decay * 0.8f, 1.0f, noiseAmt, 1.0f); break;
                case 2: hat606_.trigger(SynthDrums606::kClosedHatSpec, decay, 1.0f); break;
                case 3: hat606_.trigger(SynthDrums606::kOpenHatSpec, decay * 0.55f, 1.0f); break;   // RIDE: short open ping
                case 4: tom606_.trigger(SynthDrums606::kHighTomSpec, decay, 1.0f); break;
                default: hat606_.trigger(SynthDrums606::kOpenHatSpec, decay, 1.0f); break;          // CRASH: full open wash
            }
            break;
        case 2:  // 808
            switch (voice_) {
                case 0: bd808_.trigger(vel); break;
                case 1: sd808_.trigger(vel); break;
                case 2: hat808_.trigger(vel, false); break;                  // closed hat
                case 3: cym808_.trigger(vel, true); break;                   // RIDE: pingy ride
                case 4: tom808_.trigger(vel); break;
                default: cym808_.trigger(vel, false); break;                 // CRASH: broadband crash
            }
            break;
        default:  // 909
            switch (voice_) {
                case 0: bd909_.trigger(vel); break;
                case 1: sd909_.trigger(vel); break;
                case 2: hat808_.trigger(vel, false); break;                  // 909 hat via 808 + bright HP
                case 3: cym808_.trigger(vel, true); break;                   // 909 RIDE: bright ping
                case 4: {                                                    // 909 TOM: click + synth body
                    tom909_.trigger(vel);
                    tomBody_.trigger(72.0 * std::pow(2.0, t / 12.0), sr_);
                    break;
                }
                default: hat808_.trigger(vel, true); break;                  // 909 CRASH: wide slosh
            }
            break;
    }
}

void Drum1Module::process(const MidiEvent* evts, int n,
                          const float* inL, const float* inR,
                          float* L, float* R, int frames) {
    (void)inL; (void)inR;
    const double dt = 1.0 / sr_;
    const double tune = normToValue(specs_[2], norm_[2]);
    const double decay = normToValue(specs_[3], norm_[3]);
    const double tone = norm_[4];
    const double snap = norm_[5];
    const double noiseAmt = norm_[6];
    const double drive = 1.0 + normToValue(specs_[7], norm_[7]) * 4.0;
    const double click = norm_[11];
    const double accent = norm_[12];
    const double pan = normToValue(specs_[14], norm_[14]);
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0);
    const double decayMs = (mode_ == 1) ? (20.0 + decay * 980.0) * 0.85 : (20.0 + decay * 980.0);
    // CLICK knob drives the transient attack; toms want a sharp mallet so they
    // are not gated out by a slow attack slew.
    const double clickMod = (mode_ == 1) ? std::min(1.0, click * 1.25 + 0.1) : click;
    const double makeup = kMakeup[static_cast<size_t>(mode_)][static_cast<size_t>(voice_)];

    for (int e = 0; e < n; ++e)
        if (evts[e].type == MidiEvent::NoteOn && evts[e].b > 0) trigger();

    const double gl = vol * std::sqrt(0.5 * (1.0 - pan));
    const double gr = vol * std::sqrt(0.5 * (1.0 + pan));

    for (int i = 0; i < frames; ++i) {
        double s = 0.0;
        if (active_) {
            switch (mode_) {
                case 0:
                case 1:
                    switch (voice_) {
                        case 0: s = bd606_.process(); break;
                        case 1: s = sn606_.process(); break;
                        case 2: s = hat606_.process(); break;
                        case 3: s = hat606_.process(); break;   // RIDE stick
                        case 4: s = tom606_.process(); break;
                        default: s = hat606_.process(); break;  // CRASH wash
                    }
                    if (mode_ == 1) s = std::round(s * 2048.0) / 2048.0;  // 707 12-bit crunch
                    break;
                case 2:
                    switch (voice_) {
                        case 0: s = bd808_.processSample(static_cast<float>(tune), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(clickMod)); break;
                        case 1: s = sd808_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(noiseAmt)); break;
                        case 2: s = hat808_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap)); break;
                        case 3: s = cym808_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap), true); break;   // RIDE
                        case 4: s = tom808_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap)); break;
                        default: s = cym808_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap), false); break;  // CRASH
                    }
                    break;
                default:
                    switch (voice_) {
                        case 0: s = bd909_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap), false); break;
                        case 1: s = sd909_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(noiseAmt)); break;
                        case 2: s = hp909_.process(hat808_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap))); break;
                        case 3: s = hp909_.process(cym808_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap), true)); break;   // RIDE
                        case 4: {                                                    // TOM: body + click
                            const double body = tomBody_.process(dt, decayMs);
                            const double clk = tom909_.processSample(static_cast<float>(tune), 0.0f, static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap));
                            s = body * 0.9 + clk * 0.5;
                            break;
                        }
                        default: s = hp909_.process(hat808_.processSample(static_cast<float>(tune), static_cast<float>(clickMod), static_cast<float>(decayMs), static_cast<float>(tone), static_cast<float>(snap), true)); break;  // CRASH
                    }
                    break;
            }
            s = std::tanh(s * drive * makeup) * (0.7 + accent * 0.6);
        }
        L[i] = static_cast<float>(s * gl);
        R[i] = static_cast<float>(s * gr);
    }
}

void Drum1Module::reset() {
    active_ = false;
    bd606_.stop(); sn606_.stop(); hat606_.stop(); tom606_.stop();
    bd808_.reset(); sd808_.reset(); hat808_.reset(); cym808_.reset(); tom808_.reset();
    bd909_.reset(); sd909_.reset(); tom909_.reset();
    tomBody_.reset();
    lpf909_.reset();
}

}  // namespace expander