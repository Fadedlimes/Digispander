#pragma once
#include <array>
#include <vector>
#include <memory>

#include "Module.h"
#include "WavetableBank.h"

namespace expander {

class StrataModule : public Module {
public:
    StrataModule();
    ~StrataModule() = default;

    const char* id() const override { return "strata"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }

    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void reset() override;
    void setLibrary(std::shared_ptr<const strata::WavetableLibrary> lib) { library_ = std::move(lib); }
    bool supportsArp() const override { return true; }
    int dynamicChoiceCount(int slot) const override;
    const char* dynamicChoiceLabel(int slot, int idx) const override;

    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;

private:
    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    std::shared_ptr<const strata::WavetableLibrary> library_ = strata::makeBuiltinLibrary();
    int note_ = 60;
    double sr_ = 48000.0;
    std::vector<float> mixL_, mixR_;
};

}  // namespace expander
