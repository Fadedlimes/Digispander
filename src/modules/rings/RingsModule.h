#pragma once
#include <array>
#include <vector>

#include "Biquad.h"
#include "Module.h"
#include "StereoWidener.h"

#include "rings/dsp/part.h"
#include "rings/dsp/patch.h"
#include "rings/dsp/performance_state.h"

namespace expander {

class RingsModule : public Module {
public:
    RingsModule();
    ~RingsModule() = default;

    const char* id() const override { return "rings"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }

    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void reset() override;
    bool supportsArp() const override { return true; }

    int audioSourceTrack() const override;

    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;
    void processCtx(const ProcessContext& ctx, const MidiEvent* evts, int n,
                    float* L, float* R, int frames) override;

private:
    void processFrames(float* L, float* R, int frames, const float* inL, const float* inR);

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    rings::Part part_;
    std::vector<uint16_t> reverbBuffer_;
    rings::PerformanceState perf_{};
    rings::Patch patch_{};
    double sr_ = 48000.0;
    bool direct_ = true;
    double phaseInc_ = 1.0;
    std::vector<float> inBuf_;
    std::vector<float> outBuf_;
    float histL_[4]={}, histR_[4]={}, histInL_[4]={}, histInR_[4]={};
    bool histInit_ = false;
    double frac_ = 0.0;

    float atk_=0.001f, dec_=1.5f, sus_=1.0f, rel_=2.5f;
    float env_=0.0f; int envStage_=2; float relStart_=0.0f;
    bool strumPending_ = false;
    int tonic_ = 60;
    float volGain_ = 1.0f;
    Biquad lpf_;
    double cutSmooth_ = 18000.0;
    double resSmooth_ = 0.7;
    float width_ = 0.8f;
    StereoWidener widthStereo_;
    int model_ = 0;
};

}  // namespace expander
