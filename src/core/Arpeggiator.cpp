#include "Arpeggiator.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "MidiClock.h"
#include "ParameterMap.h"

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
    orderLen_ = 0;
    phase_ = 0.0;
    step_ = 0;
    arpNote_ = -1;
}

void Arpeggiator::setParam(int index, double norm) {
    norm = std::clamp(norm, 0.0, 1.0);
    const ArpMode oldMode = arpMode_;
    switch (index) {
        case 0: arpMode_ = static_cast<ArpMode>(std::min(2, choiceIndex(3, norm))); break;
        case 1: dir_ = static_cast<ArpDir>(std::min(5, choiceIndex(6, norm))); break;
        case 2: rate_ = std::min(7, choiceIndex(8, norm)); break;
        case 3: octaves_ = std::min(3, choiceIndex(4, norm)); break;
        case 4: gate_ = 0.10 + norm * 0.90; break;
        case 5: swing_ = 0.50 + norm * 0.25; break;
        case 6: velMode_ = static_cast<ArpVel>(std::min(2, choiceIndex(3, norm))); break;
        case 7: bpmInternal_ = 40.0 + norm * 200.0; break;
        default: break;
    }
    // HOLD -> ON/OFF: drop the latched group and tail the sounding note so it
    // can never stick. The NoteOff is emitted at offset 0 on the next process().
    if (oldMode == HOLD && arpMode_ != HOLD) {
        for (auto& l : latch_) l = false;
        orderLen_ = 0;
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
    if (arpMode_ == HOLD) {
        bool anyHeld = false;
        for (int i = 0; i < 128; ++i) anyHeld = anyHeld || held_[i];
        if (!anyHeld) {
            for (int i = 0; i < 128; ++i) latch_[i] = false;
            numNotes_ = 0;
            orderLen_ = 0;
        }
    }
    if (!held_[note]) {
        held_[note] = true;
        vel_[note] = vel;
        if (arpMode_ == HOLD) latch_[note] = true;
        bool already = false;
        for (int i = 0; i < orderLen_; ++i) if (order_[i] == note) { already = true; break; }
        if (!already && orderLen_ < kMaxNotes) order_[orderLen_++] = note;
    }
    rebuildActive();
}

void Arpeggiator::onNoteOff(int note) {
    if (note < 0 || note >= 128) return;
    held_[note] = false;
    // remove from order_ without truncating
    int w = 0;
    for (int i = 0; i < orderLen_; ++i) {
        if (order_[i] == note) continue;
        order_[w++] = order_[i];
    }
    orderLen_ = w;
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
    // Press-order list restricted to still-active notes, preserving press order.
    int m = 0;
    for (int i = 0; i < orderLen_; ++i) {
        const int note = order_[i];
        const bool on = (arpMode_ == HOLD) ? latch_[note] : held_[note];
        if (on) order_[m++] = note;
    }
    orderLen_ = m;
    // If order_ empty but notes exist, seed it.
    if (orderLen_ == 0 && numNotes_ > 0) {
        for (int i = 0; i < numNotes_ && i < kMaxNotes; ++i) order_[orderLen_++] = notes_[i];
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
    // Build full sorted multi-octave ascending index sequence first.
    struct Pair { int noteIdx; int oct; };
    Pair up[kSeqCap];
    int upLen = 0;
    for (int o = 0; o < octs; ++o)
        for (int i = 0; i < numNotes_; ++i) {
            if (upLen < kSeqCap && notes_[i] + 12 * o < 128) {
                up[upLen].noteIdx = i;
                up[upLen].oct = o;
                ++upLen;
            }
        }
    switch (dir_) {
        case UP:
            for (int i = 0; i < upLen; ++i) pushNote(notes_[up[i].noteIdx], up[i].oct);
            break;
        case DOWN:
            for (int i = upLen - 1; i >= 0; --i) pushNote(notes_[up[i].noteIdx], up[i].oct);
            break;
        case ORDER: {
            // press-order across octaves
            Pair ord[kSeqCap]; int ordLen = 0;
            for (int o = 0; o < octs; ++o)
                for (int i = 0; i < orderLen_; ++i) {
                    // find index of order_[i] in notes_
                    int ni = -1;
                    for (int j = 0; j < numNotes_; ++j) if (notes_[j] == order_[i]) { ni = j; break; }
                    if (ni >= 0 && ordLen < kSeqCap && notes_[ni] + 12 * o < 128) {
                        ord[ordLen].noteIdx = ni; ord[ordLen].oct = o; ++ordLen;
                    }
                }
            for (int i = 0; i < ordLen; ++i) pushNote(notes_[ord[i].noteIdx], ord[i].oct);
            break;
        }
        case UPDN:
            for (int i = 0; i < upLen; ++i) pushNote(notes_[up[i].noteIdx], up[i].oct);
            if (upLen > 1)
                for (int i = upLen - 2; i >= 1; --i) pushNote(notes_[up[i].noteIdx], up[i].oct);
            break;
        case DNUP:
            for (int i = upLen - 1; i >= 0; --i) pushNote(notes_[up[i].noteIdx], up[i].oct);
            if (upLen > 1)
                for (int i = 1; i <= upLen - 2; ++i) pushNote(notes_[up[i].noteIdx], up[i].oct);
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
    cycleStartTriggered_ = false;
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
                    step_ = 0;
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
                if (seqLen_ > 0 && (step_ % seqLen_) == 0) cycleStartTriggered_ = true;
                else if (dir_ == RAND && (step_ % std::max(1, numNotes_ * (octaves_ + 1))) == 0) cycleStartTriggered_ = true;
            }
        }

        const double factor = (step_ % 2 == 0) ? (2.0 * swing_) : (2.0 * (1.0 - swing_));
        phase_ += dt / (stepDur * factor);
        if (phase_ >= 1.0) {
            phase_ -= 1.0;
            if (arpNote_ >= 0) { count = emit(out, outCap, count, MidiEvent::NoteOff, arpNote_, 0, i); arpNote_ = -1; }
            ++step_;
            uint8_t v = 0;
            const int note = pickNote(step_, v);
            if (note >= 0) {
                arpNote_ = note;
                const int vel = (velMode_ == FIX) ? 100
                                : (velMode_ == ACC) ? ((step_ % 4 == 0) ? 127 : 100)
                                : (v > 0 ? v : 100);
                count = emit(out, outCap, count, MidiEvent::NoteOn, arpNote_, vel, i);
                if (seqLen_ > 0 && (step_ % seqLen_) == 0) cycleStartTriggered_ = true;
                else if (dir_ == RAND && (step_ % std::max(1, numNotes_ * (octaves_ + 1))) == 0) cycleStartTriggered_ = true;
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