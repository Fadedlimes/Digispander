#pragma once
// Real-time-safe host wrapper around the vendored OP-XY-MNMD Machinedrum DSP.
// Pure C++17, no JUCE, no heap in prepare()/trigger()/process().
// The voices run natively at 44100 Hz in 64-sample blocks; a 4-point cubic
// Hermite resampler adapts to the host rate. Page B (SRR/HPF/LPF/PAN/VOL) is
// applied at the host rate. Phase 2A: not yet wired to ModuleRegistry.
#include <cstdint>

#include "Biquad.h"
#include "MdMachines.h"

namespace expander {
namespace md {

class MdVoiceRunner {
public:
    void prepare(double hostSampleRate);

    // Select the family (THUMP/ALLOY); resets the current machine on change.
    void setFamily(MdFamily family);

    // Select a machine within the current family (reset only on change).
    void setMachine(int machineIdx);

    // Select + reset a machine (reset only on change); set pitch, velocity, trigger.
    void trigger(int machineIdx, int midiNote, float velocity, float velSens);

    void setSlot(int slot, int value127);  // 0..7, overrides the machine default
    void setPageB(float hpfHz, float lpfHz, float srr, float pan, float volDb);
    void setDrive(float drive) { drive_ = drive; }

    void process(float* L, float* R, int frames);
    void reset();

    int currentMachine() const { return machine_; }
    double hostSampleRate() const { return sr_; }

private:
    void ensureMachine(int idx);
    void renderBlock();
    float next441();
    float resample();
    void applyPageB(float& s);

    double sr_ = 44100.0;
    bool direct_ = true;
    double phaseInc_ = 1.0;

    MdFamily family_ = MdFamily::THUMP;
    int machine_ = -1;
    MdState state_{};
    ::md::Common common_{};
    opxy::i32 slot_[8] = {};
    opxy::u32 pitchBuf_[opxy::block_frames] = {};
    opxy::i32 blockBuf_[opxy::block_frames] = {};
    int blockPos_ = opxy::block_frames;

    float hist_[4] = {};
    double frac_ = 0.0;
    bool histInit_ = false;
    float level_ = 1.0f;
    float velGain_ = 1.0f;

    // Page B
    float hpfHz_ = 0.0f, lpfHz_ = 20000.0f, srr_ = 0.0f, pan_ = 0.0f, volDb_ = 0.0f;
    float drive_ = 0.0f;
    Biquad hpf_, lpf_;
    bool hpfOn_ = false, lpfOn_ = false;
    int srrHold_ = 1;
    double srrPhase_ = 0.0;
    float held_ = 0.0f;
    float gl_ = 1.0f, gr_ = 1.0f, volGain_ = 1.0f;
    bool pageBDirty_ = true;
};

}  // namespace md
}  // namespace expander