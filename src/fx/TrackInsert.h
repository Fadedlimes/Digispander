#pragma once

namespace expander {

// Per-track insert FX (formerly Drive/SAT only), selectable per track:
//   0 = SAT    tanh saturation (the original Drive behaviour)
//   1 = CRUSH  sample-and-hold decimation + bit-depth quantization
//              (silence deadzone: no static on near-silent input)
//   2 = FOLD   West-Coast sine wavefolder with soft tanh ceiling
// All state is fixed-size scalars; prepare()/reset() only clear memory --
// process() never allocates, locks, or touches JUCE.
class TrackInsert {
public:
    enum class Type { Sat = 0, Crush = 1, Fold = 2 };

    void prepare(double sampleRate);
    void setAmount(double amount);  // clamped 0..1 (slot-4 normalised amount)
    void setType(int type);         // clamped 0..2
    int type() const { return type_; }
    void process(float* L, float* R, int frames);
    void reset();

private:
    double amount_ = 0.0;
    int type_ = 0;
    double sr_ = 48000.0;

    // CRUSH state (shared stereo-linked hold counter).
    double crushHoldL_ = 0.0;
    double crushHoldR_ = 0.0;
    int crushCounter_ = 0;
};

}  // namespace expander
