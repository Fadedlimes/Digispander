#pragma once

#include <array>

#include "Module.h"
#include "Biquad.h"

namespace expander {

class PdModule : public Module {
public:
    PdModule();
    const char* id() const override { return "pd"; }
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
        double p1 = 0.0, p2 = 0.0;
        double i1 = 0.0, i2 = 0.0;
        double amp = 0.0, flt = 0.0;
        double cut = 4000.0, res = 2.0;
        int note = -1;
        bool active = false;
        Biquad lp;
    };

    double adsr(double& env, double a, double d, double s, double r, bool gate, double dt);
    double curve(double p, int type, double amount) const;
    int allocVoice();

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_;
    std::array<Voice, 8> voices_;
    double sr_ = 48000.0;
    int curve_ = 0;
};

}  // namespace expander