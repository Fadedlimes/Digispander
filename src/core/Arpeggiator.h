#pragma once
#include <algorithm>

#include <cstdint>

#include "Module.h"

namespace expander {

// Real-time-safe arpeggiator. Fixed-capacity note buffer, no heap allocation on
// the audio thread. Hosted by Channel; emits sample-accurate NoteOn/NoteOff pairs
// into the channel's Module. Tempo follows Digitakt MIDI Clock (0xF8) when active,
// otherwise the internal BPM. 8 Page-C parameters.
class Arpeggiator {
public:
    void prepare(double sampleRate);
    void reset();

    void setParam(int index, double norm);  // 0..7
    void setInternalBpm(double bpm) { bpmInternal_ = std::clamp(bpm, 40.0, 240.0); }
    bool enabled() const { return arpMode_ != OFF; }
    int currentNote() const { return arpNote_; }
    bool cycleStartTriggered() const { return cycleStartTriggered_; }

    // Feed this channel's incoming events; fill `out` (capacity outCap) with the
    // events to hand to the Module. Returns the number of output events.
    int process(const MidiEvent* in, int n, MidiEvent* out, int outCap, int frames);

    static constexpr int kNumParams = 8;

private:
    enum ArpMode { OFF = 0, ON = 1, HOLD = 2 };
    enum ArpDir { UP = 0, DOWN = 1, UPDN = 2, DNUP = 3, RAND = 4, ORDER = 5 };
    enum ArpVel { KEY = 0, FIX = 1, ACC = 2 };

    static constexpr int kMaxNotes = 16;

    void onNoteOn(int note, int vel);
    void onNoteOff(int note);
    void rebuildActive();
    int pickNote(int step, uint8_t& velOut) const;
    double stepBeats() const;
    int emit(MidiEvent* out, int cap, int count, MidiEvent::Type type, int note, int vel, int off);

    double sr_ = 48000.0;
    double bpmInternal_ = 120.0;

    ArpMode arpMode_ = OFF;
    ArpDir dir_ = UP;
    int rate_ = 2;   // 1/4
    int octaves_ = 0;  // 0 -> 1 octave
    double gate_ = 0.5;
    double swing_ = 0.5;
    ArpVel velMode_ = KEY;

    bool held_[128] = {false};
    bool latch_[128] = {false};
    int vel_[128] = {0};
    // Held keys tracked while the arp is OFF (so OFF->ON can release them cleanly).
    bool passthroughHeld_[128] = {false};
    int passthroughVel_[128] = {0};
    int notes_[kMaxNotes] = {0};   // ascending, for UP/DOWN/UPDN/DNUP
    int order_[kMaxNotes] = {0};   // press order, for ORDER
    int numNotes_ = 0;
    int orderLen_ = 0;
    int seq_[kMaxNotes * 4] = {0};  // expanded step sequence (up to 4 octaves)
    uint8_t seqVel_[kMaxNotes * 4] = {0};  // per-step base velocity (un-shifted)
    int seqLen_ = 0;

    double phase_ = 0.0;
    int step_ = 0;
    int arpNote_ = -1;
    bool wasEnabled_ = false;
    bool cycleStartTriggered_ = false;
    bool pendingNoteOff_ = false;
    int pendingOffNote_ = -1;
    int pendingOffNotes_[16] = {0};
    int pendingOffCount_ = 0;
    uint32_t lastResetSeq_ = 0;
    mutable uint32_t rng_ = 0x1234567u;
};

}  // namespace expander