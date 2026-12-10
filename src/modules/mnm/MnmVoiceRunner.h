#pragma once
#include <cstdint>

#include "Biquad.h"
#include "MnmMachines.h"

namespace expander {
namespace mnm {

class MnmVoiceRunner {
public:
    void prepare(double hostSampleRate);
    void setMachine(int machineIdx);
    void reset();
    void trigger(int machineIdx, int midiNote, float velocity, float velSens, float glide);
    void noteOff(int midiNote);
    void setSlot(int slot, int value127);
    void setPageB(float atk, float dec, float sus, float rel, float cutoff, float reso, float glide, float volDb);
    void process(float* L, float* R, int frames);

private:
    void ensureMachine(int idx);
    void renderBlock();
    float next441();
    float resample();
    void applyPageB(float& s);

    double sr_ = 44100.0;
    bool direct_ = true;
    double phaseInc_ = 1.0;

    int machine_ = -1;
    MnmState state_{};
    ::md::Common common_{};
    opxy::i32 slot_[8] = {};
    opxy::u32 pitchBuf_[opxy::block_frames] = {};
    opxy::i32 blockBuf_[opxy::block_frames] = {};
    int blockPos_ = opxy::block_frames;

    // note stack
    int held_[16] = {};
    int heldCount_ = 0;
    int currentNote_ = 60;
    int targetNote_ = 60;
    float glide_ = 0.0f;
    float glidePos_ = 0.0f; // current pitch offset in semitones

    // ADSR
    float atk_ = 0.005f, dec_ = 0.35f, sus_ = 0.7f, rel_ = 0.15f;
    float env_ = 0.0f;
    int envStage_ = 0; // 0 attack,1 decay,2 sustain,3 release
    float relStart_ = 0.0f;

    float hist_[4] = {};
    double frac_ = 0.0;
    bool histInit_ = false;
    float velGain_ = 1.0f;

    float cutoff_ = 18000.0f, reso_ = 0.7f, volDb_ = -4.0f;
    float cutSmooth_ = 18000.0f, resoSmooth_ = 0.7f;
    float smoothK_ = 0.001f;
    Biquad lpf_;
    float volGain_ = 1.0f;
    bool pageBDirty_ = true;
};

}  // namespace mnm
}  // namespace expander
