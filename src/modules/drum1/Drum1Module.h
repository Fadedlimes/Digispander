#pragma once

#include <array>

#include "Module.h"
#include "Biquad.h"

#include "BassDrum.hpp"
#include "Snare.hpp"
#include "HiHats.hpp"
#include "Toms.hpp"

#include "Engine808_BD.h"
#include "Engine808_SD.h"
#include "Engine808_Hats.h"
#include "Engine808_Cymbal.h"
#include "Engine808_Toms.h"
#include "Engine909_BD.h"
#include "Engine909_SD.h"
#include "Engine909_Toms.h"

namespace expander {

class Drum1Module : public Module {
public:
    Drum1Module();
    const char* id() const override { return "drum1"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }
    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void process(const MidiEvent* evts, int n,
                 const float* inL, const float* inR,
                 float* L, float* R, int frames) override;
    void reset() override;
    bool supportsArp() const override { return false; }

private:
    // Pitch-swept sine body used to reinforce the 909 tom (whose bridged-T tank
    // only produces a short mallet click). Gives a real, tunable tom fundamental.
    struct SynthTom {
        double phase = 0.0, inc = 0.0, baseInc = 0.0, amp = 0.0;
        void trigger(double f, double sr) {
            phase = 0.0;
            baseInc = f / sr;
            inc = baseInc * 1.9;
            amp = 1.0;
        }
        double process(double dt, double decayMs) {
            const double k = 1.0 - std::exp(-dt / 0.030);
            inc += (baseInc - inc) * k;
            phase += inc; if (phase >= 1.0) phase -= 1.0;
            const double tau = 0.001 * decayMs / 6.907755;
            amp *= std::exp(-dt / tau);
            if (amp < 1e-4) amp = 0.0;
            return std::sin(6.283185307179586 * phase) * amp;
        }
        void reset() { phase = inc = baseInc = amp = 0.0; }
    };

    void trigger();

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_;
    double sr_ = 48000.0;
    int mode_ = 2;   // 0=606 1=707 2=808 3=909
    int voice_ = 0;  // 0=kick 1=snare 2=hat 3=ride 4=tom 5=crash
    bool active_ = false;
    double noiseSeed_ = 12345.0;
    SynthTom tomBody_;

    // Simple606 voices (606 + 707)
    SynthDrums606::BassDrumVoice bd606_;
    SynthDrums606::SnareVoice sn606_;
    SynthDrums606::MetalHiHatVoice hat606_;
    SynthDrums606::TomVoice tom606_;
    // SimpleX0X 808 engines
    SimpleX0X::Engine808_BD bd808_;
    SimpleX0X::Engine808_SD sd808_;
    SimpleX0X::Engine808_Hat hat808_;
    SimpleX0X::Engine808_Cymbal cym808_;
    SimpleX0X::Engine808_Tom tom808_;
    // SimpleX0X 909 engines
    SimpleX0X::Engine909_BD bd909_;
    SimpleX0X::Engine909_SD sd909_;
    SimpleX0X::Engine909_Tom tom909_;
    Biquad lpf909_;  // top-end ceiling for 909 hats/cymbals
    Biquad hp909_;   // bright 909 hat highpass
};

}  // namespace expander