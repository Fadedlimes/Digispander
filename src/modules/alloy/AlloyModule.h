#pragma once
// ALLOY: 22 Machinedrum snare/hat/cymbal/perc voices (OP-XY-MNMD DSP) as a
// 16-slot module. Pure C++17, no JUCE. Page A = 8 machine slots (dynamic
// labels), Page B = Page B.
#include <array>

#include "MdVoiceRunner.h"
#include "Module.h"

namespace expander {

class AlloyModule : public Module {
public:
    AlloyModule();

    const char* id() const override { return "alloy"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }

    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void reset() override;
    bool supportsArp() const override { return false; }

    int machineChoiceParamIndex() const override { return 0; }
    bool isParamSlotActive(int index, int machineChoice) const override;
    const char* dynamicParamName(int index, int machineChoice) const override;

    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;

private:
    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    md::MdVoiceRunner runner_;
    int machine_ = 0;
    const char* machineNames_[22] = {};
};

}  // namespace expander