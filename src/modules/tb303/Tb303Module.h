#pragma once

#include <array>

#include "Module.h"
#include "rosic_Open303.h"

namespace expander {

class Tb303Module : public Module {
public:
    Tb303Module();
    const char* id() const override { return "tb303"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }
    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void process(const MidiEvent* evts, int n,
                 const float* inL, const float* inR,
                 float* L, float* R, int frames) override;
    void reset() override;

private:
    std::array<ParamSpec, 16> specs_;
    rosic::Open303 synth_;
    std::array<double, 16> norm_;
    double sr_ = 48000.0;
    double cutTarget_ = 800.0, cutSmooth_ = 800.0, resTarget_ = 20.0, resSmooth_ = 20.0;
    bool firstBlock_ = true;
};

}  // namespace expander