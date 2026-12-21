#pragma once

#include <array>

#include "Module.h"
#include "Biquad.h"
#include "StereoWidener.h"

namespace expander {

class VaPolyModule : public Module {
public:
    VaPolyModule();
    const char* id() const override { return "vapoly"; }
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
        double p1 = 0.0, p2 = 0.0, p3 = 0.0;
        double i1 = 0.0, i2 = 0.0, i3 = 0.0;
        double amp = 0.0, flt = 0.0;
        double cut = 3000.0, res = 2.0;
        double curFreq = 0.0, targetFreq = 0.0;
        int note = -1;
        bool active = false;   // gate
        Biquad lp;
    };

    double adsr(double& env, double a, double d, double s, double r, bool gate, double dt);
    int allocVoice(int note);

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_;
    std::array<Voice, 8> voices_;
    double sr_ = 48000.0;
    double lastFreq_ = 0.0;
    StereoWidener width_;
};

}  // namespace expander