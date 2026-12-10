#pragma once
#include <array>
#include <vector>

#include "Biquad.h"
#include "Module.h"

#include "plaits/dsp/voice.h"
#include "stmlib/utils/buffer_allocator.h"

namespace expander {

class PlaitsModule : public Module {
public:
    PlaitsModule();
    ~PlaitsModule();

    const char* id() const override { return "plaits"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }

    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void reset() override;
    bool supportsArp() const override { return true; }

    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;

private:
    void processFrames(float* L, float* R, int frames);
    void seedFilter();  // (re)seeds Page B filter smoothers from current norms

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    static constexpr int kVoices = 4;
    std::vector<uint8_t> scratch_;
    stmlib::BufferAllocator allocator_;
    plaits::Voice voices_[kVoices];
    bool voiceActive_[kVoices] = {};
    int voiceAge_[kVoices] = {};
    int nextVoice_ = 0;
    int note_ = 60;

    double sr_ = 48000.0;
    std::vector<float> outBuf_, auxBuf_;
    // ADSR external
    float atk_=0.001f, dec_=1.5f, sus_=1.0f, rel_=0.35f;
    float volGain_ = 1.0f;
    // Page B stereo LPF (slots 12/13), coeffs updated per sample.
    Biquad lpfL_, lpfR_;
    double cutSmooth_ = 18000.0;
    double resSmooth_ = 0.7;
};

}  // namespace expander
