#pragma once

#include <array>

#include "Module.h"
#include "Biquad.h"

namespace expander {

class FmModule : public Module {
public:
    FmModule();
    const char* id() const override { return "fm"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }
    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void process(const MidiEvent* evts, int n,
                 const float* inL, const float* inR,
                 float* L, float* R, int frames) override;
    void reset() override;

private:
    struct Voice {
        double p[4] = {0.0, 0.0, 0.0, 0.0};
        double inc[4] = {0.0, 0.0, 0.0, 0.0};
        double amp = 0.0, modEnv = 0.0;
        double cut = 4000.0, res = 2.0;
        int note = -1;
        bool active = false;
        Biquad lp;
    };

    double adsr(double& env, double a, double d, double s, double r, bool gate, double dt);
    int allocVoice();

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_;
    std::array<Voice, 8> voices_;
    double sr_ = 48000.0;
    int ops_ = 3;
    int algo_ = 0;
};

}  // namespace expander