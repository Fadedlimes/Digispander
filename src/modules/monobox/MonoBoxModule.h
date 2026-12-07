#pragma once
#include <array>

#include "MnmVoiceRunner.h"
#include "Module.h"

namespace expander {

class MonoBoxModule : public Module {
public:
    MonoBoxModule();

    const char* id() const override { return "monobox"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }

    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void reset() override;
    bool supportsArp() const override { return true; }

    int machineChoiceParamIndex() const override { return 0; }
    bool isParamSlotActive(int index, int machineChoice) const override;
    const char* dynamicParamName(int index, int machineChoice) const override;

    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;

private:
    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    mnm::MnmVoiceRunner runner_;
    int machine_ = 0;
    const char* machineNames_[8] = {};
};

}  // namespace expander
