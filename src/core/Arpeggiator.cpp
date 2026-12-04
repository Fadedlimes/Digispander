#include "Arpeggiator.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "MidiClock.h"

namespace expander {

namespace {
// Step length in beats for each RATE choice: 1/1,1/2,1/4,1/8,1/8T,1/16,1/16T,1/32.
constexpr double kRateBeats[8] = {4.0, 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};
}  // namespace

void Arpeggiator::prepare(double sampleRate) {
    sr_ = sampleRate;
    reset();
}

void Arpeggiator::reset() {
    for (int i = 0; i < 128; ++i) { held_[i] = false; latch_[i] = false; vel_[i] = 0; }
    for (int i = 0; i < kMaxNotes; ++i) { notes_[i] = 0; order_[i] = 0; }
    numNotes_ = 0;
    phase_ = 0.0;
    step_ = 0;
    arpNote_ = -1;
}

void Arpeggiator::setParam(int index, double norm) {
    norm = std::clamp(norm, 0.0, 1.0);
    switch (index) {
        case 0: arpMode_ = static_cast<ArpMode>(std::min(2, static_cast<int>(norm * 3.0))); break;
        case 1: dir_ = static_cast<ArpDir>(std::min(5, static_cast<int>(norm * 6.0))); break;
        case 2: rate_ = std::min(7, static_cast<int>(norm * 8.0)); break;
        case 3: octaves_ = std::min(3, static_cast<int>(norm * 4.0)); break;  // 0..3 -> 1..4 oct
        case 4: gate_ = 0.10 + norm * 0.90; break;
        case 5: swing_ = 0.50 + norm * 0.25; break;
        case 6: velMode_ = static_cast<ArpVel>(std::min(2, static_cast<int>(norm * 3.0))); break;
        case 7: bpmInternal_ = 40.0 + norm * 200.0; break;
        default: break;
    }
}

void Arpeggiator::onNoteOn(int note, int vel) {
    if (note < 0 || note >= 128) return;
    // In HOLD, a fresh press after all keys were released starts a new latch.
    if (arpMode_ == HOLD) {
        bool anyHeld = false;
        for (int i = 0; i < 128; ++i) anyHeld = anyHeld || held_[i];
        if (!anyHeld) {
            for (int i = 0; i < 128; ++i) latch_[i] = false;
            numNotes_ = 0;
        }
    }
    if (!held_[note]) {
        held_[note] = true;
        vel_[note] = vel;
        if (arpMode_ == HOLD) latch_[note] = true;
        if (numNotes_ < kMaxNotes) order_[numNotes_++] = note;
    }
    rebuildActive();
}

void Arpeggiator::onNoteOff(int note) {
    if (note < 0 || note >= 128) return;
    held_[note] = false;
    // Rebuild the active set from held (ON) or latch (HOLD).
    rebuildActive();
}

void Arpeggiator::rebuildActive() {
    // Gather the active notes.
    int n = 0;
    int tmp[kMaxNotes];
    for (int i = 0; i < 128 && n < kMaxNotes; ++i) {
        const bool on = (arpMode_ == HOLD) ? latch_[i] : held_[i];
        if (on) tmp[n++] = i;
    }
    numNotes_ = n;
    for (int i = 0; i < n; ++i) notes_[i] = tmp[i];  // ascending
    // Press-order list restricted to still-active notes.
    int m = 0;
    for (int i = 0; i < numNotes_ && m < kMaxNotes; ++i) {
        const int note = order_[i];
        const bool on = (arpMode_ == HOLD) ? latch_[note] : held_[note];
        if (on) order_[m++] = note;
    }

    // Build the step sequence (fixed capacity 64 = kMaxNotes * 4 octaves).
    seqLen_ = 0;
    if (dir_ == RAND) { seqLen_ = 0; return; }
    auto pushUp = [&](int oct) { for (int i = 0; i < numNotes_; ++i) seq_[seqLen_++] = notes_[i] + 12 * oct; };
    auto pushDown = [&](int oct) { for (int i = numNotes_ - 1; i >= 0; --i) seq_[seqLen_++] = notes_[i] + 12 * oct; };
    const int octs = octaves_ + 1;
    switch (dir_) {
        case UP:   for (int o = 0; o < octs; ++o) pushUp(o); break;
        case DOWN: for (int o = 0; o < octs; ++o) pushDown(o); break;
        case ORDER: for (int o = 0; o < octs; ++o) for (int i = 0; i < numNotes_; ++i) seq_[seqLen_++] = order_[i] + 12 * o; break;
        case UPDN:
            for (int o = 0; o < octs; ++o) pushUp(o);
            for (int o = octs - 1; o >= 0; --o) for (int i = numNotes_ - 2; i >= 0; --i) seq_[seqLen_++] = notes_[i] + 12 * o;
            break;
        case DNUP:
            for (int o = 0; o < octs; ++o) pushDown(o);
            for (int o = octs - 1; o >= 0; --o) for (int i = 1; i < numNotes_; ++i) seq_[seqLen_++] = notes_[i] + 12 * o;
            break;
        default: break;
    }
    if (seqLen_ <= 0 && numNotes_ > 0) { seq_[0] = notes_[0]; seqLen_ = 1; }
}

int Arpeggiator::pickNote(int step) const {
    if (numNotes_ <= 0) return -1;
    if (dir_ == RAND) {
        rng_ = rng_ * 1664525u + 1013904223u;
        const int idx = (rng_ >> 8) % numNotes_;
        rng_ = rng_ * 1664525u + 1013904223u;
        const int oct = (rng_ >> 8) % (octaves_ + 1);
        return notes_[idx] + 12 * oct;
    }
    return seq_[step % seqLen_];
}

double Arpeggiator::stepBeats() const {
    return kRateBeats[std::clamp(rate_, 0, 7)];
}

int Arpeggiator::emit(MidiEvent* out, int cap, int count, MidiEvent::Type type, int note, int vel, int off) {
    if (count >= cap) return count;
    MidiEvent e{};
    e.type = type;
    e.channel = 0;
    e.a = note;
    e.b = vel;
    e.sampleOffset = off;
    out[count] = e;
    return count + 1;
}

int Arpeggiator::process(const MidiEvent* in, int n, MidiEvent* out, int outCap, int frames) {
    const double dt = 1.0 / sr_;
    const int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const uint32_t rseq = g_midiClock.resetSeq.load(std::memory_order_relaxed);
    if (rseq != lastResetSeq_) { lastResetSeq_ = rseq; phase_ = 0.0; step_ = 0; }

    int count = 0;

    if (!enabled()) {
        // Clean tail: silence any arp note before passing MIDI straight through.
        if (wasEnabled_ && arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, 0); arpNote_ = -1; }
        wasEnabled_ = false;
        for (int i = 0; i < n; ++i) count = emit(out, outCap, count, in[i].type, in[i].a, in[i].b, in[i].sampleOffset);
        return count;
    }
    wasEnabled_ = true;

    // Capture held keys; pass non-note events (CC/pitch/aftertouch) through.
    for (int i = 0; i < n; ++i) {
        const MidiEvent& e = in[i];
        if (e.type == MidiEvent::NoteOn && e.b > 0) onNoteOn(e.a, e.b);
        else if (e.type == MidiEvent::NoteOff || (e.type == MidiEvent::NoteOn && e.b == 0)) onNoteOff(e.a);
        else if (e.type != MidiEvent::NoteOn) count = emit(out, outCap, count, e.type, e.a, e.b, e.sampleOffset);
    }

    // Effective tempo: external MIDI Clock when flowing, else internal BPM.
    const bool clkActive = g_midiClock.active.load(std::memory_order_relaxed) != 0 &&
                           (nowMs - g_midiClock.lastTickMs.load(std::memory_order_relaxed)) < 1000;
    const double extBpm = g_midiClock.bpm.load(std::memory_order_relaxed);
    double bpm = (clkActive && extBpm > 1.0) ? extBpm : bpmInternal_;
    bpm = std::clamp(bpm, 40.0, 240.0);
    const double stepDur = (60.0 / bpm) * stepBeats();

    if (numNotes_ > 0 && arpNote_ < 0 && phase_ < gate_) {
        arpNote_ = pickNote(step_);
        if (arpNote_ >= 0) {
            int vel = 100;
            if (velMode_ == KEY) { vel = vel_[arpNote_ & 127]; if (vel <= 0) vel = 100; }
            else if (velMode_ == ACC) vel = (step_ % 4 == 0) ? 127 : 100;
            count = emit(out, outCap, count, MidiEvent::NoteOn, arpNote_, vel, 0);
        }
    }

    for (int i = 0; i < frames; ++i) {
        if (numNotes_ <= 0) {
            if (arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, i); arpNote_ = -1; }
            continue;
        }
        const double factor = (step_ % 2 == 0) ? (2.0 * swing_) : (2.0 * (1.0 - swing_));
        phase_ += dt / (stepDur * factor);
        if (phase_ >= 1.0) {
            phase_ -= 1.0;
            if (arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, i); arpNote_ = -1; }
            ++step_;
            if (dir_ != RAND && seqLen_ > 0) step_ %= seqLen_;
            arpNote_ = pickNote(step_);
            if (arpNote_ >= 0) {
                int vel = 100;
                if (velMode_ == KEY) { vel = vel_[arpNote_ & 127]; if (vel <= 0) vel = 100; }
                else if (velMode_ == ACC) vel = (step_ % 4 == 0) ? 127 : 100;
                count = emit(out, outCap, count, MidiEvent::NoteOn, arpNote_, vel, i);
            }
        } else if (arpNote_ >= 0 && phase_ >= gate_) {
            count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, i);
            arpNote_ = -1;
        }
    }

    // Safety: never leave a dangling arp note at the end of a fully-decayed block.
    if (numNotes_ <= 0 && arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, frames - 1); arpNote_ = -1; }
    return count;
}

}  // namespace expander