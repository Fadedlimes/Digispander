#pragma once
#include <array>
#include <vector>
#include <memory>
#include <cmath>
#include <atomic>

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
    float uniPhaseL = 0.0f;
    float uniPhaseR = 0.0f;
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

    void setLibrary(std::shared_ptr<const strata::WavetableLibrary> lib) { std::atomic_store(&library_, std::move(lib)); }
    std::shared_ptr<const strata::WavetableLibrary> library() const { return std::atomic_load(&library_); }

    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;

private:
    void resetDspState();  // centralize DSP state initialization (ctor/prepare/reset)

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    std::shared_ptr<const strata::WavetableLibrary> library_ = strata::makeBuiltinLibrary();
    std::vector<StrataVoice> voices_;
    double sr_ = 48000.0;
    std::vector<float> mixL_, mixR_;
    std::vector<float> posBuf_;  // pre-computed per-sample smoothed POS (no heap in process)
    float svfIc1L_ = 0.0f, svfIc2L_ = 0.0f, svfIc1R_ = 0.0f, svfIc2R_ = 0.0f;
    float cutoffSmooth_ = 18000.0f, resoSmooth_ = 0.7f;
    float atk_=0.008f, dec_=0.6f, sus_=0.75f, rel_=0.35f;
    float volGain_ = 1.0f;
    float volGainSmooth_ = 1.0f;
    float posSmooth_ = 0.25f;
};

}  // namespace expander
