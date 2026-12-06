#pragma once

#include <array>

#include "Module.h"
#include "Biquad.h"

#include "Snare.hpp"
#include "HiHats.hpp"

#include "Engine808_SD.h"
#include "Engine808_Hats.h"
#include "Engine808_Cymbal.h"
#include "Engine909_SD.h"

namespace expander {

// Snare + Hat/Ride/Crash (single voice per track). 8x2 params, all audible.
class SnareHatModule : public Module {
public:
    SnareHatModule();
    const char* id() const override { return "snarehat"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }
    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void process(const MidiEvent* evts, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;
    void reset() override;
    bool supportsArp() const override { return false; }

private:
    void trigger();
    void recalcTone();

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_;
    double sr_ = 48000.0;
    int mode_ = 2;    // 0=606 1=707 2=808 3=909
    int voice_ = 0;   // 0=SNARE 1=CL HAT 2=OP HAT 3=RIDE 4=CRASH
    bool active_ = false;
    bool toneDirty_ = true;
    bool choking_ = false;
    double chokeEnv_ = 1.0;
    double decimHold_ = 0.0, heldSample_ = 0.0;
    double velGain_ = 1.0;
    uint32_t rng_ = 0x87654321u;
    Biquad hpf_, lpf_, colorShelf_;

    SynthDrums606::SnareVoice sn606_;
    SynthDrums606::MetalHiHatVoice hat606_;
    SimpleX0X::Engine808_SD sd808_;
    SimpleX0X::Engine808_Hat hat808_;
    SimpleX0X::Engine808_Cymbal cym808_;
    SimpleX0X::Engine909_SD sd909_;
};

}  // namespace expander