#pragma once

#include <array>
#include <cstdint>

#include "Biquad.h"
#include "Module.h"

namespace expander {

// Clean-room Helmholtz stick-slip bowed string with acoustic body resonator:
//   phase-accum Helmholtz saw -> bow-position comb -> rosin whisper + attack bite
//   -> single tuned delay tail (damped) -> 4-band wooden body -> symmetric M/S diffuser.
// 8 polyphonic voices; per-voice fixed-size delay line only.
// No heap allocation after construction, no locks, no JUCE: all state is
// std::array/scalar members cleared in prepare()/reset().
class BowedModule : public Module {
public:
    BowedModule();

    const char* id() const override { return "bowed"; }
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
    static constexpr int kTailSize = 8192;
    static constexpr int kDiffuserSize = 512;
    static constexpr int kBodyBands = 4;

    struct Voice {
        // Phase accumulator for Helmholtz saw (0..1 per period).
        double phase = 0.0;
        // Single tuned delay tail (damped ring).
        std::array<float, kTailSize> tail{};
        int tailWrite = 0;
        double tailLp = 0.0;      // tail absorption 1-pole state
        double dcState = 0.0;     // tail ~18 Hz DC blocker state
        // Bow-arm ADSR + dynamics.
        double env = 0.0;         // bow-arm ADSR level 0..1
        double tailGain = 1.0;    // post-release ring fade (1 -> 0)
        int tailLeft = 0;         // samples of release ring remaining
        int stage = 0;            // 0 idle, 1 atk, 2 dec, 3 sus, 4 rel, 5 tail
        int note = -1;
        double vel = 0.0;
        uint32_t rng = 22222u;
        uint64_t age = 0;         // monotonic trigger counter (steal tie-breaks)
        // Helpers
        double vibPhase = 0.0;
        double vibFade = 0.0;     // ~80 ms vibrato fade-in after trigger
        double bite = 0.0;        // attack bow-grab transient level (decaying)
        double prevOut = 0.0;     // previous output sample (for PolyBLEP)
        double rosinLp = 0.0;     // rosin bandpass SVF low state
        double rosinBp = 0.0;     // rosin bandpass SVF band state
    };

    // Per-block control snapshot computed in process() and consumed by
    // tickVoice() -- avoids recomputing ParamSpec conversions per sample.
    struct TickParams {
        double bowVel = 0.7, pressure = 0.55, bowPos = 0.16, rosin = 0.25;
        double bodyAmt = 0.55, damping = 0.35, vibAmt = 0.18, width = 0.35;
        double bendMult = 1.0, octaveMult = 1.0;
        double atkRate = 0.0, decRate = 0.0, susLvl = 0.85, relRate = 0.0;
        double tailFb = 0.78, tailLpCoeff = 0.5, dcCoeff = 0.0024, biteDecay = 0.999, tailSamples = 8640.0;
        double sideHpCoeff = 0.039, sideOrthoAlpha = 0.00008;
        int diffuserLenL = 53;
        int diffuserLenR = 83;
    };

    void seedFilter();  // (re)seeds Page B filter smoothers from current norms
    int allocVoice(int note);
    void triggerVoice(int v, int note, double vel);
    void releaseVoice(Voice& vc);
    void clearVoice(Voice& vc);
    double noiseWhite(Voice& vc);  // xorshift white noise in [-1, 1]
    double svfBandpass(double& low, double& band, double input, double fCoeff, double damp);
    // PolyBLEP saw: 2*p - 1 - polyblep(p, dt)
    double helmholtzSaw(double p, double dt, double pressure);
    // Bow-position comb: s(p) - s(p - bowPos), normalized by 1/(0.35 + sin(pi*bowPos))
    double bowPositionComb(double p, double dt, double pressure, double bowPos);
    void tickVoice(Voice& vc, const TickParams& tp, int voiceIdx, double& monoOut);

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    std::array<Voice, kVoices> voices_{};
    uint64_t triggerCounter_ = 0;
    double bendSemis_ = 0.0;  // pitch bend in semitones, clamped -2..+2

    double sr_ = 48000.0;
    // Wooden body resonator bank (module-level, on summed bridge signal):
    // 4 parallel SVF bandpasses ~190 / ~430 / ~880 / ~2100 Hz.
    std::array<double, kBodyBands> bodyLow_{};
    std::array<double, kBodyBands> bodyBand_{};
    // Symmetric Mid/Side diffuser (module-level, after body mix).
    std::array<float, kDiffuserSize> apL_{};
    std::array<float, kDiffuserSize> apR_{};
    int apWrite_ = 0;
    double sideHpState_ = 0.0;
    double sideCov_ = 0.0;
    double sideVar_ = 0.0;
    // Page B stereo LPF (slots 12/13), coeffs updated per sample.
    Biquad lpfL_, lpfR_;
    double cutSmooth_ = 18000.0;
    double resSmooth_ = 0.707;
};

}  // namespace expander
