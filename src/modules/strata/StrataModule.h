#pragma once
#include <array>
#include <vector>
#include <memory>
#include <cmath>

#include "Module.h"
#include "Biquad.h"
#include "WavetableBank.h"

namespace expander {

struct StrataVoice {
    bool active = false;
    bool gate = false;
    int note = 60;
    float env = 0.0f;
    float phase = 0.0f;
    float subPhase = 0.0f;
    int age = 0;
};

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
    bool supportsArp() const override { return true; }

    int dynamicChoiceCount(int slot) const override;
    const char* dynamicChoiceLabel(int slot, int idx) const override;

    void setLibrary(std::shared_ptr<const strata::WavetableLibrary> lib) { library_ = std::move(lib); }
    std::shared_ptr<const strata::WavetableLibrary> library() const { return library_; }

    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;

private:
    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    std::shared_ptr<const strata::WavetableLibrary> library_ = strata::makeBuiltinLibrary();
    std::vector<StrataVoice> voices_;
    double sr_ = 48000.0;
    std::vector<float> mixL_, mixR_;
    Biquad lpf_; bool lpfOn_=false;
    float atk_=0.008f, dec_=0.6f, sus_=0.75f, rel_=0.35f;
    float volGain_ = 1.0f;
};

}  // namespace expander
