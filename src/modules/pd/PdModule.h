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
        double amp = 0.0;
        double dcwEnv = 0.0;    // CZ DCW (timbre) envelope: attack -> decay to 0
        bool dcwPeak = false;   // attack finished, now in DCW decay phase
        double dcEst = 0.0;     // per-voice DC blocker state (zero-mean bursts)
        double cut = 18000.0, res = 0.707;
        int note = -1;
        bool active = false;
        Biquad lp;
    };

    double adsr(double& env, double a, double d, double s, double r, bool gate, double dt);
    // Authentic Casio CZ phase-distortion sample for waveform `type` (0..7)
    // at phase p (0..1) and effective DCW depth dcw (0..1). At dcw == 0 every
    // type collapses to a pure -cos(2*pi*p) sine.
    double czSample(double p, int type, double dcw) const;
    int allocVoice();

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_;
    std::array<Voice, 8> voices_;
    double sr_ = 48000.0;
    int wave1_ = 0;  // Line 1 CZ waveform (0..7)
    int wave2_ = 5;  // Line 2 CZ waveform (0..7), default RES-SAW

    // WIDTH stereo chorus: fixed ring (4096 samples >= 21 ms @192 kHz),
    // written every sample regardless of width so temporal WIDTH sweeps
    // never hear an empty buffer. Cleared in prepare()/reset().
    static constexpr int kChorusSize = 4096;
    std::array<float, kChorusSize> chorusBuf_{};
    int chorusWrite_ = 0;
    double chorusPhase_ = 0.0;  // 0.45 Hz sine LFO phase (cycles)
};

}  // namespace expander
