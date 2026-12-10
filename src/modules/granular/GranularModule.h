#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "Module.h"
#include "Biquad.h"

namespace expander {

class GranularModule : public Module {
public:
    GranularModule();
    const char* id() const override { return "granular"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }
    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void process(const MidiEvent* evts, int n,
                 const float* inL, const float* inR,
                 float* L, float* R, int frames) override;
    void processCtx(const ProcessContext& ctx, const MidiEvent* evts, int n,
                    float* L, float* R, int frames) override;
    bool wantsAudioInput() const override { return true; }
    int audioSourceTrack() const override { return (src_ >= 1 && src_ <= 16) ? src_ : 0; }
    bool supportsArp() const override { return false; }
    int activeGrains() const;
    void reset() override;

    float inPeak() const { return inPeak_.load(std::memory_order_relaxed); }
    float bufPeak() const { return bufPeak_.load(std::memory_order_relaxed); }
    float outPeak() const { return outPeak_.load(std::memory_order_relaxed); }
    int srcIndex() const { return src_; }
    int mode() const { return mode_; }

private:
    struct Grain { double pos = 0.0; double inc = 0.0; double age = 0.0; double len = 1.0; double pan = 0.0; double amp = 0.0; bool active = false; };
    void spawnGrain(double basePos, double pitch, double pan);
    double readRing(const std::vector<float>& ring, double pos) const;

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_;
    std::vector<float> internal_;
    std::vector<float> ringL_, ringR_;
    std::vector<float> frozenL_, frozenR_;
    bool frozen_ = false;
    int src_ = 0;      // 0=INT, 1..16=TRK, 17=EXT
    int mode_ = 0;     // 0=LIVE, 1=THRU, 2=FRZ
    int write_ = 0;
    double sr_ = 48000.0;
    double spawnAccum_ = 0.0;
    double spawnPhase_ = 0.0;
    int spawnCount_ = 0;
    std::array<Grain, 32> grains_;
    Biquad lpL_, lpR_;
    double cutSmooth_ = 10000.0;
    double resSmooth_ = 1.5;
    std::atomic<float> inPeak_{0}, bufPeak_{0}, outPeak_{0};
};

}  // namespace expander