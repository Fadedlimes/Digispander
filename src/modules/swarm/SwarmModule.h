#pragma once

#include <array>
#include <cstdint>

#include "Biquad.h"
#include "Module.h"

namespace expander {

// Oscillator-cluster engine: 4 polyphonic voices, each a cluster of 9
// PolyBLEP oscillators with staggered pitch-slew ("swarm") convergence,
// per-oscillator organic flutter, cross-phase modulation, and a per-voice
// stereo resonant low-pass with envelope modulation. Fixed-size state
// only: no heap allocation, no locks, no JUCE.
class SwarmModule : public Module {
public:
    SwarmModule();

    const char* id() const override { return "swarm"; }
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
    static constexpr int kVoices = 4;
    static constexpr int kOscs = 9;
    // Symmetric pan law positions for the 9 oscillators (scaled by WIDTH).
    static constexpr double kOscPan[kOscs] = {0.0, -0.35, 0.35, -0.65, 0.65, -0.88, 0.88, -1.0, 1.0};

    enum EnvStage { kIdle = 0, kAttack, kDecay, kSustain, kRelease };

    struct Voice {
        std::array<double, kOscs> phase{};
        std::array<double, kOscs> curHz{};       // slewed base Hz per oscillator
        std::array<double, kOscs> flutter{};     // smoothed random-walk state
        std::array<uint32_t, kOscs> rng{};
        double env = 0.0;
        int stage = kIdle;
        int note = -1;
        double vel = 1.0;
        double prevOsc = 0.0;  // last oscillator sample (CROSS chaining)
        double cutSmooth = 3200.0;
        double resSmooth = 1.4;
        Biquad lpL, lpR;
    };

    int allocVoice();
    void triggerVoice(Voice& v, int note, double vel, double baseHz);
    double polyblep(double t, double dt) const;
    double oscSample(double phase, double inc, double wave) const;  // SINE->TRI->SAW->SQR morph

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    std::array<Voice, kVoices> voices_{};
    int nextVoice_ = 0;
    double lastNoteHz_ = -1.0;  // previous triggered base Hz (SWARM seeding)
    double bendSemis_ = 0.0;

    double sr_ = 48000.0;
};

}  // namespace expander
