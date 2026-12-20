#pragma once
// COMPLEX: pure-C++20 West-Coast Complex Oscillator + Buchla Wavefolder +
// Vactrol Low-Pass Gate synth engine (Module #17). No JUCE, no heap, no locks.
//   MODE: LIN FM / TZFM / RM / SYNC (carrier + modulator FM pair)
//   CARR: Carrier Sine -> Tri -> Saw morph (equal-RMS compensated)
//   MOD:  Modulator Sine -> Tri -> Saw -> Sqr morph
//   RATIO: Quantized modulator ratio x0.5..x8 (10 steps)
//   FM AMT: Smooth modulation depth
//   FOLD: Multi-stage Buchla sinusoidal wavefolder with RMS-balanced output
//   SYM: Pre-folder DC asymmetry bias (followed by per-voice L/R DC blocker so
//       output has zero DC offset!)
//   LPG: Vactrol Low-Pass Gate (BOTH / LPF / VCA / PLUCK)
//   Page B (locked melodic parity): ATK / DEC / SUS / REL / CUTOFF / RESO /
//   WIDTH / VOL, calibrated to -16 dBFS unity headroom.
//   8-voice polyphony with gentle voice stealing + MIDI PitchBend (±2 semis).
#include <array>
#include <cmath>

#include "Biquad.h"
#include "Module.h"
#include "StereoWidener.h"

namespace expander {

class ComplexModule : public Module {
public:
    ComplexModule();

    const char* id() const override { return "complex"; }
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

    // ---- Oscillator waves (bandlimited via morph, not polyBLEP; simple is fine
    //      for FM synthesis where sidebands are the point) ----
    static double carrierWave(double phase, double wave);  // Sine -> Tri -> Saw
    static double modWave(double phase, double wave);      // Sine -> Tri -> Saw -> Sqr

    // ---- Buchla sinusoidal wavefolder ----
    static double wavefold(double x, double fold);

    // ---- One-pole DC blocker (separate L/R state, never shared) ----
    static double dcBlock(double x, double& x1, double& y1);

    // ---- Voice ----
    struct Voice {
        double phaseC = 0.0;   // carrier phase [0,1)
        double phaseM = 0.0;   // modulator phase [0,1)
        double incC = 0.0;     // carrier phase increment per sample
        double incM = 0.0;     // modulator phase increment per sample
        double env = 0.0;      // ADSR envelope 0..1
        int envStage = 0;      // 0 idle,1 atk,2 dec,3 sus,4 rel
        double noteHz = 0.0;   // current smoothed pitch (Hz)
        int note = -1;
        double velGain = 1.0;
        bool active = false;
        bool gate = false;
        // Separate L/R filter states -- NEVER reuse one Biquad across L and R.
        Biquad lpfL, lpfR;
        // Separate L/R DC blockers.
        double dcLx1 = 0.0, dcLy1 = 0.0;
        double dcRx1 = 0.0, dcRy1 = 0.0;
        // Vactrol LPG state.
        double vactrol = 0.0;
        bool plucked = false;  // PLUCK mode: struck once, then decays regardless of gate
        int pluckTicks = 0;    // PLUCK rise counter (samples)
    };

    int allocVoice();
    void startNote(int note, double vel);
    void releaseAll();
    double noteHz(int note) const;

    // Per-sample smoothed parameter cache.
    struct Params {
        int mode = 1;            // 0 LIN FM,1 TZFM,2 RM,3 SYNC
        double carr = 0.0;       // 0..1 wave morph
        double mod = 0.0;        // 0..1 wave morph
        double ratio = 2.0;      // quantized modulator ratio
        double fmAmt = 0.35;     // 0..1
        double fold = 0.40;      // 0..1
        double sym = 0.0;        // -1..1 bipolar
        int lpg = 0;             // 0 BOTH,1 LPF,2 VCA,3 PLUCK
        double atkMs = 5.0;
        double decMs = 280.0;
        double susPct = 50.0;
        double relMs = 350.0;
        double cutoffHz = 4500.0;
        double reso = 1.6;
        double width = 0.55;
        double volDB = -16.0;
    };

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    Params p_;
    std::array<Voice, kVoices> voices_;

    double sr_ = 48000.0;
    double invSr_ = 1.0 / 48000.0;
    double bendSemis_ = 0.0;
    StereoWidener width_;

    double lastFiniteL_ = 0.0, lastFiniteR_ = 0.0;
};

}  // namespace expander
