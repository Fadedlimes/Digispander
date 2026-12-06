#pragma once

#include <array>

#include "Module.h"
#include "Biquad.h"

#include "BassDrum.hpp"
#include "Toms.hpp"

#include "Engine808_BD.h"
#include "Engine808_Toms.h"
#include "Engine909_BD.h"
#include "Engine909_Toms.h"

namespace expander {

// Kick + Tom (single voice per track). 8x2 params, all audible.
class KickTomModule : public Module {
public:
    KickTomModule();
    const char* id() const override { return "kicktom"; }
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
    int mode_ = 3;    // 0=606 1=707 2=808 3=909
    int voice_ = 0;   // 0=KICK 1=LO TOM 2=HI TOM
    bool active_ = false;
    bool toneDirty_ = true;
    double sweepEnv_ = 0.0, clickEnv_ = 0.0;
    double velGain_ = 1.0;
    double subPhase_ = 0.0, subInc_ = 0.0, subAmp_ = 0.0;
    double tomBodyPhase_ = 0.0, tomBodyAmp_ = 0.0, tomSweepEnv_ = 0.0;
    uint32_t rng_ = 0x12345678u;
    Biquad hpf_, lpf_, toneShelf_;

    SynthDrums606::BassDrumVoice bd606_;
    SynthDrums606::TomVoice tom606_;
    SimpleX0X::Engine808_BD bd808_;
    SimpleX0X::Engine808_Tom tom808_;
    SimpleX0X::Engine909_BD bd909_;
    SimpleX0X::Engine909_Tom tom909_;
};

}  // namespace expander