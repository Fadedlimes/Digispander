#pragma once

#include <array>
#include <cstdint>

#include "Biquad.h"
#include "Module.h"

namespace expander {

// Clean-room Erica Synths Steampipe-inspired physical model:
//   STEAM (airy exciter) -> dual-mode tuned PIPE -> symmetric DIFFUSER.
// 8 polyphonic voices; per-voice fixed-size dual bore delay lines
// (fundamental + 2nd-harmonic pipes, independently driven/feedback).
// No heap allocation after construction, no locks, no JUCE: all state is
// std::array/scalar members cleared in prepare()/reset().
class FluteModule : public Module {
public:
    FluteModule();

    const char* id() const override { return "flute"; }
    int numParams() const override { return 16; }
    int numConfigParams() const override { return 0; }
    const ParamSpec* params() const override { return specs_.data(); }

    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;
    void reset() override;
    bool supportsArp() const override { return true; }

private:
    static constexpr int kVoices = 8;
    static constexpr int kBoreSize = 8192;
    static constexpr int kDiffuserSize = 512;

    struct Voice {
        // Fixed-size bore delay lines (zero allocation after construction):
        // bore = fundamental pipe (f0), bore2 = 2nd-harmonic pipe (2f0).
        std::array<float, kBoreSize> bore{};
        std::array<float, kBoreSize> bore2{};
        int boreWrite = 0;
        int bore2Write = 0;
        double boreLp = 0.0;      // pipe absorption 1-pole states (fund / 2nd)
        double boreLp2 = 0.0;
        double dcState = 0.0;     // in-loop ~20 Hz DC blocker states (fund / 2nd)
        double dcState2 = 0.0;
        double svfLowA = 0.0;     // STEAM air SVFs: A = fundamental band, B = chiff band
        double svfBandA = 0.0;
        double svfLowB = 0.0;
        double svfBandB = 0.0;
        double flowPhase = 0.0;   // sine breath-flow core phase
        double vibPhase = 0.0;
        double vibFade = 0.0;     // ~80 ms vibrato fade-in after trigger
        double chiff = 0.0;       // soft attack air transient level (decaying)
        double env = 0.0;         // breath-pressure ADSR level 0..1
        double tailGain = 1.0;    // post-release ring fade (1 -> 0)
        int tailLeft = 0;         // samples of release ring remaining
        int stage = 0;            // 0 idle, 1 atk, 2 dec, 3 sus, 4 rel, 5 tail
        int note = -1;
        double vel = 0.0;
        uint32_t rng = 22222u;
        uint64_t age = 0;         // monotonic trigger counter (steal tie-breaks)
        // DIFFUSER: symmetric all-pass rings (L/R, opposite-sign g).
        std::array<float, kDiffuserSize> apL{};
        std::array<float, kDiffuserSize> apR{};
        int apWrite = 0;
        double sideHpState = 0.0; // ~300 Hz 1-pole HPF state on Side signal
        double sideCov = 0.0;     // running cov(mono, sideHp) for orthogonalisation
        double sideVar = 0.0;     // running var(mono)
    };

    // Per-block control snapshot computed in process() and consumed by
    // tickVoice() -- avoids recomputing ParamSpec conversions per sample.
    struct TickParams {
        double breath = 0.7, steam = 0.4, damping = 0.4;
        double noiseAmt = 0.35, vibRate = 4.8, vibAmt = 0.2;
        double overblow = 0.0, width = 0.3;
        double bendMult = 1.0, octaveMult = 1.0;
        double atkRate = 0.0, decRate = 0.0, susLvl = 0.85, relRate = 0.0;
        double lpCoeff = 0.63, dcCoeff = 0.0026, chiffDecay = 0.999, tailSamples = 8640.0;
        double sideHpCoeff = 0.039;
        double sideOrthoAlpha = 0.00008;
        int diffuserLenL = 53;
        int diffuserLenR = 83;
    };

    void seedFilter();  // (re)seeds Page B filter smoothers from current norms
    int allocVoice(int note);
    void triggerVoice(int v, int note, double vel);
    void releaseVoice(Voice& vc);
    void clearVoice(Voice& vc);
    double noiseWhite(Voice& vc);  // xorshift white noise in [-1, 1]
    void tickVoice(Voice& vc, const TickParams& tp, double& outL, double& outR);
    double svfBandpass(double& low, double& band, double input, double fCoeff, double damp);

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    std::array<Voice, kVoices> voices_{};
    uint64_t triggerCounter_ = 0;
    double bendSemis_ = 0.0;  // pitch bend in semitones, clamped -2..+2

    double sr_ = 48000.0;
    // Page B stereo LPF (slots 12/13), coeffs updated per sample.
    Biquad lpfL_, lpfR_;
    double cutSmooth_ = 18000.0;
    double resSmooth_ = 0.707;
};

}  // namespace expander
