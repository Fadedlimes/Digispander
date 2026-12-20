#pragma once

#include <array>

#include "Module.h"
#include "Biquad.h"

namespace expander {

class SuperWaveModule : public Module {
public:
    SuperWaveModule();
    const char* id() const override { return "superwave"; }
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
        std::array<double, 7> phase{{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}};
        std::array<double, 7> driftInc{{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}};
        std::array<double, 7> driftPhase{{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}};
        double inc = 0.0;
        double amp = 0.0, flt = 0.0;
        double cut = 4000.0, res = 2.0;
        int note = -1;
        bool active = false;
        // Distinct L/R filter states -- never reuse one Biquad across L and R.
        Biquad lpL, lpR, hpL, hpR;
    };

    double adsr(double& env, double a, double d, double s, double r, bool gate, double dt);
    double polyblep(double t, double dt) const;
    double oscSample(double phase, double inc, double wave, double pw) const;
    int allocVoice();

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_;
    std::array<Voice, 8> voices_;
    double sr_ = 48000.0;
    double wave_ = 0.0;       // continuous 0 saw .. 1 square .. 2 tri
    double voiceCount_ = 7.0; // continuous 1..7
};

}  // namespace expander
