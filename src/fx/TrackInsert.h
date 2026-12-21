#pragma once
// TrackInsert: multi-parameter drop-in FX slot (7 types x 8 params).
// All state pre-allocated in prepare(); zero heap/locks in process().
// Separate L/R filter & delay states -- never reuse a Biquad across L and R!
#include <array>
#include <cstdint>
#include <vector>

#include "Biquad.h"
#include "Module.h"

namespace expander {

class TrackInsert {
public:
    enum class Type : int {
        Sat = 0,    // Analog Saturator
        Crush = 1,  // Bitcrusher / Decimator
        Fold = 2,   // West-Coast Wavefolder
        Chorus = 3, // Stereo Dimension Chorus
        Phaser = 4, // 6-Stage Stereo Allpass Phaser
        Flange = 5, // Stereo Feedback Flanger
        Filter = 6, // Stereo Resonant SVF/Biquad Filter + Drive
    };
    static constexpr int kNumTypes = 7;
    static constexpr int kNumParams = 8;

    // ---- Metadata ----
    static const char* typeName(int type);                 // "SAT", "CRSH", ...
    static std::array<ParamSpec, kNumParams> paramSpecs(int type);  // names, ranges, defaults, hints

    TrackInsert();                    // default: SAT with default params
    void prepare(double sampleRate);
    void setType(int type);           // clamped 0..6; resets DSP state
    int type() const { return type_; }
    void setBypass(bool b);
    bool bypass() const { return bypass_; }

    // ---- Per-param control (0..1 normalized) ----
    void setParam(int slot, double norm);  // slot 0..7
    double param(int slot) const;          // returns normalized 0..1

    // ---- Backward-compatible amount control ----
    // Drives overall insert intensity/wet. For SAT/CRUSH/FOLD this maps to
    // the MIX/intensity param (slot 7). For modulation/filter FX it drives
    // MIX (slot 7) so turning up STRIP INS engages the insert output.
    void setAmount(double amount);
    double amount() const { return amount_; }

    void resetParamsToDefaults(int type);
    void process(float* inL, float* inR, float* outL, float* outR, int frames);
    void process(float* L, float* R, int frames);  // in-place (L/R in = out)
    void reset();

private:
    int type_ = 0;
    bool bypass_ = false;
    double amount_ = 0.0;  // overall intensity / wet (0..1)
    double sr_ = 48000.0;

    // Per-param normalized values (0..1).
    double p_[kNumParams] = {};

    // ---- DSP state (separate L/R) ----
    Biquad lpfL_, lpfR_, hpfL_, hpfR_;
    // Chorus/Flanger delay lines + per-voice LFO/flange phases (never reset per-sample).
    std::vector<float> delayL_, delayR_;
    int delayWrite_ = 0;
    double chorusPhaseL_ = 0.0, chorusPhaseR_ = 0.0;
    double flangePhase_ = 0.0;
    double filterLfo_ = 0.0;
    // Phaser allpass cascade: one independent first-order state per stage per channel.
    double apLX1_[6] = {}, apLY1_[6] = {};
    double apRX1_[6] = {}, apRY1_[6] = {};
    double phaserLfo_ = 0.0;
    // Flanger feedback filter.
    double fbLpL_ = 0.0, fbLpR_ = 0.0;
    // Decimator hold/counter state (separate L/R, never reset per-sample).
    int crushCounterL_ = 0, crushCounterR_ = 0;
    double crushHoldL_ = 0.0, crushHoldR_ = 0.0;
    // Saturation DC blocker (separate L/R).
    double dcLx1_ = 0.0, dcLy1_ = 0.0, dcRx1_ = 0.0, dcRy1_ = 0.0;
    // Phaser feedback state (feedback is applied to the comb output before stage 0).
    double fbStateL_ = 0.0, fbStateR_ = 0.0;
    // CRUSH decimator: xorshift32 RNG for jitter perturbation + hold/counter state.
    uint32_t crushRng_ = 0x12345678u;

    // ---- DSP helpers ----
    static double dcBlock(double x, double& x1, double& y1);
    static double wavefold(double x, double fold);
    static double oscSine(double phase);
    static double oscTri(double phase);
    static double oscSaw(double phase);
    static double oscSqr(double phase);
};

}  // namespace expander
