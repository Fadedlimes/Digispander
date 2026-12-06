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
    sr_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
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
    const ArpMode oldMode = arpMode_;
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
    // HOLD -> ON/OFF: drop the latched group and tail the sounding note so it
    // can never stick. The NoteOff is emitted at offset 0 on the next process().
    if (oldMode == HOLD && arpMode_ != HOLD) {
        for (auto& l : latch_) l = false;
        rebuildActive();  // ON rebuilds from held_; OFF yields an empty pool
        if (arpNote_ >= 0) {
            pendingNoteOff_ = true;
            pendingOffNote_ = arpNote_;
            arpNote_ = -1;
        }
        phase_ = 0.0;
        step_ = 0;
    }
    // ON/HOLD -> OFF: remember the currently held keys so a later OFF->ON can
    // release them cleanly (they were only in held_/latch_ while enabled).
    if (oldMode != OFF && arpMode_ == OFF) {
        for (int n = 0; n < 128; ++n) {
            passthroughHeld_[n] = held_[n];
            passthroughVel_[n] = vel_[n];
        }
    }
    // OFF -> ON/HOLD: release sustained passthrough notes on the synth (NoteOff at
    // offset 0 next block) and hand them to the arp so it takes over immediately.
    if (oldMode == OFF && arpMode_ != OFF) {
        pendingOffCount_ = 0;
        for (int n = 0; n < 128; ++n) {
            if (!passthroughHeld_[n]) continue;
            if (pendingOffCount_ < 16) pendingOffNotes_[pendingOffCount_++] = n;
            held_[n] = true;
            vel_[n] = passthroughVel_[n];
            if (arpMode_ == HOLD) latch_[n] = true;
        }
        rebuildActive();
        phase_ = 0.0;
        step_ = 0;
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
    constexpr int kSeqCap = kMaxNotes * 4;
    auto pushNote = [&](int note, int oct) {
        if (seqLen_ >= kSeqCap || note < 0 || note >= 128) return;
        seq_[seqLen_] = note + 12 * oct;
        seqVel_[seqLen_] = static_cast<uint8_t>(std::clamp(vel_[note], 0, 127));
        ++seqLen_;
    };
    const int octs = octaves_ + 1;
    switch (dir_) {
        case UP:   for (int o = 0; o < octs; ++o) for (int i = 0; i < numNotes_; ++i) pushNote(notes_[i], o); break;
        case DOWN: for (int o = 0; o < octs; ++o) for (int i = numNotes_ - 1; i >= 0; --i) pushNote(notes_[i], o); break;
        case ORDER:
            for (int o = 0; o < octs; ++o) for (int i = 0; i < numNotes_; ++i) pushNote(order_[i], o);
            break;
        case UPDN:
            for (int o = 0; o < octs; ++o) for (int i = 0; i < numNotes_; ++i) pushNote(notes_[i], o);
            for (int o = octs - 1; o >= 0; --o) for (int i = numNotes_ - 2; i >= 0; --i) pushNote(notes_[i], o);
            break;
        case DNUP:
            for (int o = 0; o < octs; ++o) for (int i = numNotes_ - 1; i >= 0; --i) pushNote(notes_[i], o);
            for (int o = octs - 1; o >= 0; --o) for (int i = 1; i < numNotes_; ++i) pushNote(notes_[i], o);
            break;
        default: break;
    }
    if (seqLen_ <= 0 && numNotes_ > 0) pushNote(notes_[0], 0);
}

int Arpeggiator::pickNote(int step, uint8_t& velOut) const {
    if (numNotes_ <= 0) { velOut = 0; return -1; }
    if (dir_ == RAND) {
        rng_ = rng_ * 1664525u + 1013904223u;
        const int idx = (rng_ >> 8) % numNotes_;
        rng_ = rng_ * 1664525u + 1013904223u;
        const int oct = (rng_ >> 8) % (octaves_ + 1);
        velOut = static_cast<uint8_t>(std::clamp(vel_[notes_[idx]], 0, 127));
        return std::clamp(notes_[idx] + 12 * oct, 0, 127);
    }
    // Guard: seqLen_ can be stale/0 when dir_ was changed (e.g. RAND->UP) on the
    // UI thread without a rebuild yet -- `step % seqLen_` would be a SIGFPE.
    if (seqLen_ <= 0) {
        velOut = static_cast<uint8_t>(std::clamp(vel_[notes_[0]], 0, 127));
        return std::clamp(notes_[0], 0, 127);
    }
    int s = step % seqLen_;
    if (s < 0) s += seqLen_;
    int note = seq_[s];
    if (note < 0 || note > 127) { note = notes_[0]; velOut = static_cast<uint8_t>(std::clamp(vel_[notes_[0]], 0, 127)); }
    else velOut = seqVel_[s];
    return std::clamp(note, 0, 127);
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
    const double nowSeconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const uint32_t rseq = g_midiClock.resetSeq.load(std::memory_order_relaxed);
    if (rseq != lastResetSeq_) {
        lastResetSeq_ = rseq;
        phase_ = 0.0;
        step_ = 0;
        if (arpNote_ >= 0) { pendingNoteOff_ = true; pendingOffNote_ = arpNote_; arpNote_ = -1; }
    }

    int count = 0;

    // Deferred NoteOff (HOLD exit / clock stop) emitted at offset 0.
    if (pendingNoteOff_) {
        count = emit(out, outCap, count, MidiEvent::NoteOff, pendingOffNote_, 0, 0);
        pendingNoteOff_ = false;
        pendingOffNote_ = -1;
    }
    // Deferred passthrough NoteOffs (OFF->ON/HOLD) at offset 0.
    for (int k = 0; k < pendingOffCount_; ++k)
        count = emit(out, outCap, count, MidiEvent::NoteOff, pendingOffNotes_[k], 0, 0);
    pendingOffCount_ = 0;

    if (!enabled()) {
        // Clean tail: silence any arp note before passing MIDI straight through.
        if (wasEnabled_ && arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, 0); arpNote_ = -1; }
        wasEnabled_ = false;
        for (int i = 0; i < n; ++i) {
            const MidiEvent& e = in[i];
            if (e.a >= 0 && e.a < 128) {
                if (e.type == MidiEvent::NoteOn && e.b > 0) {
                    passthroughHeld_[e.a] = true;
                    passthroughVel_[e.a] = e.b;
                } else if (e.type == MidiEvent::NoteOff ||
                           (e.type == MidiEvent::NoteOn && e.b == 0)) {
                    passthroughHeld_[e.a] = false;
                }
            }
            count = emit(out, outCap, count, e.type, e.a, e.b, e.sampleOffset);
        }
        return count;
    }
    wasEnabled_ = true;

    // Effective tempo: external MIDI Clock when flowing, else internal BPM.
    const bool clkActive = g_midiClock.isActive(nowSeconds);
    const double extBpm = g_midiClock.bpm.load(std::memory_order_relaxed);
    double bpm = (clkActive && extBpm > 1.0) ? extBpm : bpmInternal_;
    bpm = std::clamp(bpm, 40.0, 240.0);
    const double stepDur = (60.0 / bpm) * stepBeats();

    // Local, sampleOffset-sorted copy of the input (stack, no heap).
    MidiEvent ev[256];
    int nn = std::min(n, 256);
    for (int k = 0; k < nn; ++k) ev[k] = in[k];
    for (int a = 1; a < nn; ++a) {
        const MidiEvent key = ev[a];
        int b = a - 1;
        while (b >= 0 && ev[b].sampleOffset > key.sampleOffset) { ev[b + 1] = ev[b]; --b; }
        ev[b + 1] = key;
    }

    int evt = 0;
    for (int i = 0; i < frames; ++i) {
        bool freshChord = false;
        while (evt < nn && ev[evt].sampleOffset == i) {
            const MidiEvent& e = ev[evt];
            if (e.type == MidiEvent::NoteOn && e.b > 0) {
                const int before = numNotes_;
                onNoteOn(e.a, e.b);
                if (before == 0 && numNotes_ > 0) freshChord = true;
            } else if (e.type == MidiEvent::NoteOff || (e.type == MidiEvent::NoteOn && e.b == 0)) {
                const int before = numNotes_;
                onNoteOff(e.a);
                // Pool emptied (e.g. 15/16 -> 16/16 release): tail the arp note
                // NOW at this sample so a same-block new trig starts cleanly.
                if (before > 0 && numNotes_ == 0 && arpNote_ >= 0) {
                    count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, i);
                    arpNote_ = -1;
                }
            } else {
                count = emit(out, outCap, count, e.type, e.a, e.b, 0);
            }
            ++evt;
        }

        // Fresh chord/trig arriving: start step 1 sample-accurately with full gate.
        if (freshChord && arpNote_ < 0) { phase_ = 0.0; step_ = 0; }

        if (numNotes_ <= 0) {
            if (arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, i); arpNote_ = -1; }
            continue;
        }

        if (arpNote_ < 0 && phase_ < gate_) {
            uint8_t v = 0;
            const int note = pickNote(step_, v);
            if (note >= 0) {
                arpNote_ = note;
                const int vel = (velMode_ == FIX) ? 100
                                : (velMode_ == ACC) ? ((step_ % 4 == 0) ? 127 : 100)
                                : (v > 0 ? v : 100);
                count = emit(out, outCap, count, MidiEvent::NoteOn, arpNote_, vel, i);
            }
        }

        const double factor = (step_ % 2 == 0) ? (2.0 * swing_) : (2.0 * (1.0 - swing_));
        phase_ += dt / (stepDur * factor);
        if (phase_ >= 1.0) {
            phase_ -= 1.0;
            if (arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, i); arpNote_ = -1; }
            ++step_;
            if (dir_ != RAND && seqLen_ > 0) step_ %= seqLen_;
            uint8_t v = 0;
            const int note = pickNote(step_, v);
            if (note >= 0) {
                arpNote_ = note;
                const int vel = (velMode_ == FIX) ? 100
                                : (velMode_ == ACC) ? ((step_ % 4 == 0) ? 127 : 100)
                                : (v > 0 ? v : 100);
                count = emit(out, outCap, count, MidiEvent::NoteOn, arpNote_, vel, i);
            }
        } else if (arpNote_ >= 0 && phase_ >= gate_) {
            count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, i);
            arpNote_ = -1;
        }
    }

    // Pass through any remaining events (offset beyond the block) at the last sample.
    while (evt < nn) { count = emit(out, outCap, count, ev[evt].type, ev[evt].a, ev[evt].b, frames - 1); ++evt; }

    // Safety: never leave a dangling arp note at the end of a fully-decayed block.
    if (numNotes_ <= 0 && arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, frames - 1); arpNote_ = -1; }
    return count;
}

}  // namespace expander