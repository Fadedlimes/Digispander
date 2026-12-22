#include "PlaitsModule.h"  // first: pulls stmlib/dsp.h which defines TEST
#ifdef TEST
#undef TEST
#endif

#include "test_util.h"

#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

#include "AudioEngine.h"
#include "Channel.h"
#include "MidiClock.h"
#include "ModLfo.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"

using namespace expander;

namespace {

// Render one block through the engine; returns peak |L|.
float renderBlock(AudioEngine& e, const MidiEvent* ev, int n, int frames) {
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    e.render(ptrs.data(), ev, n, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    float peak = 0.0f;
    for (float v : oL) peak = std::max(peak, std::fabs(v));
    return peak;
}

MidiEvent ccEv(int ch, int cc, int val) {
    MidiEvent e{};
    e.type = MidiEvent::CC; e.channel = ch; e.a = cc; e.b = val;
    return e;
}

MidiEvent noteEv(int ch, int note, int vel) {
    MidiEvent e{};
    e.type = MidiEvent::NoteOn; e.channel = ch; e.a = note; e.b = vel;
    return e;
}

void setSinLfo(ModLfo& l) {
    l.prepare(48000.0);
    l.setParam(0, 1.0 / 24.0);  // DEST = SYNTH slot 0
    l.setParam(1, 1.0 / 6.0);   // WAVE = SIN
    l.setParam(2, 0.5);         // SPD
    l.setParam(3, 0.0);         // MULT = FREE (0.05..20 Hz; SPD 0.5 -> 1 Hz)
    l.setParam(5, 0.25);        // PHASE
    l.setParam(6, 0.0);         // MODE = FREE
    l.setParam(7, 1.0);         // DEPTH = +1
}

}  // namespace

TEST(clock_jitter_holds_and_steps) {
    // 120 BPM, 24 PPQN, +/-3 ms alternating USB jitter: after settling the
    // estimate must stay within +/-0.1 BPM; a step to 140 must lock < 1 s.
    MidiClockState mc;
    double t = 1000.0;
    mc.onTickAt(t);
    const double dt120 = 60.0 / (120.0 * 24.0);
    for (int i = 0; i < 480; ++i) {
        t += dt120 + ((i % 2 == 0) ? 0.003 : -0.003);
        mc.onTickAt(t);
        if (i >= 240) CHECK(std::fabs(mc.bpm.load() - 120.0) <= 0.1);
    }
    CHECK_NEAR(mc.bpm.load(), 120.0, 0.1);

    const double dt140 = 60.0 / (140.0 * 24.0);
    const double tStep = t;
    double lockSec = -1.0;
    for (int i = 0; i < 240; ++i) {
        t += dt140;
        mc.onTickAt(t);
        if (lockSec < 0.0 && std::fabs(mc.bpm.load() - 140.0) <= 0.5) lockSec = t - tStep;
    }
    CHECK(lockSec > 0.0 && lockSec < 1.0);
    CHECK_NEAR(mc.bpm.load(), 140.0, 0.1);

    // Large step down (interval +47%): outlier-reject + 6-tick re-lock path.
    const double dt95 = 60.0 / (95.0 * 24.0);
    const double tStep2 = t;
    double lock2 = -1.0;
    for (int i = 0; i < 240; ++i) {
        t += dt95;
        mc.onTickAt(t);
        if (lock2 < 0.0 && std::fabs(mc.bpm.load() - 95.0) <= 0.5) lock2 = t - tStep2;
    }
    CHECK(lock2 > 0.0 && lock2 < 1.0);
}

TEST(clock_stop_and_pause_reset) {
    MidiClockState mc;
    double t = 500.0;
    mc.onTickAt(t);
    const double dt120 = 60.0 / (120.0 * 24.0);
    for (int i = 0; i < 48; ++i) { t += dt120; mc.onTickAt(t); }
    CHECK_NEAR(mc.bpm.load(), 120.0, 0.1);

    mc.stopAt(t + 0.01);
    CHECK(mc.active.load() == 0);
    CHECK(!mc.isActive(mc.lastTickMs.load() * 0.001));

    // After stop(), a fresh tempo must lock from scratch (no stale window):
    // two ticks at 90 BPM are enough for the trimmed-mean of one interval.
    const double dt90 = 60.0 / (90.0 * 24.0);
    double t2 = t + 10.0;
    mc.onTickAt(t2);
    t2 += dt90;
    mc.onTickAt(t2);
    CHECK_NEAR(mc.bpm.load(), 90.0, 0.1);

    // A >= 0.5 s pause also resets: next spaced pair re-locks cleanly.
    t2 += 2.0;
    mc.onTickAt(t2);
    t2 += dt120;
    mc.onTickAt(t2);
    CHECK_NEAR(mc.bpm.load(), 120.0, 0.1);

    // Double-stop detection: two stops < 500 ms apart bump the sequence.
    MidiClockState ds;
    ds.stopAt(100.0);
    CHECK(ds.doubleStopSeq.load() == 0);
    ds.stopAt(100.3);
    CHECK(ds.doubleStopSeq.load() == 1);
    ds.stopAt(101.0);  // 700 ms after the second stop: not a double-stop
    CHECK(ds.doubleStopSeq.load() == 1);
}

TEST(panic_notes_preserves_lfo_phase) {
    Channel ch;
    ch.prepare(48000.0, 512);
    ModLfo control;
    setSinLfo(ch.lfos(0));
    setSinLfo(control);

    // Advance both LFOs identically into mid-cycle.
    for (int i = 0; i < 3; ++i) {
        const float a = ch.lfos(0).advance(4800, 120.0);
        const float b = control.advance(4800, 120.0);
        CHECK_NEAR(a, b, 1e-6);
    }
    ch.panicNotes();  // must NOT reset LFO phase/hold
    for (int i = 0; i < 4; ++i) {
        const float a = ch.lfos(0).advance(4800, 120.0);
        const float b = control.advance(4800, 120.0);
        CHECK_NEAR(a, b, 1e-6);
    }
    // Full reset() DOES re-seed phase from PHASE (0.25): compare against a
    // fresh LFO that was reset the same way.
    ModLfo fresh;
    setSinLfo(fresh);
    fresh.reset();
    ch.reset();
    CHECK_NEAR(ch.lfos(0).advance(4800, 120.0), fresh.advance(4800, 120.0), 1e-6);
}

TEST(panic_cc_guard_and_learn) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("vapoly"));
    e.setMidiRx(0);
    e.setCcBank(1);  // CC 70..85 -> slots 0..15

    MidiEvent ev = ccEv(0, 73, 0);  // slot 3 (CUTOFF) = 0
    (void)renderBlock(e, &ev, 1, frames);
    CHECK_NEAR(e.paramMirror(0, 3), 0.0, 1e-6);
    CHECK(e.lastCcNumber() == 73);

    // Sounding note, then panic CC120: silences and must not be learned.
    ev = noteEv(0, 60, 100);
    float peak = 0.0f;
    for (int i = 0; i < 4; ++i) peak = std::max(peak, renderBlock(e, &ev, 1, frames));
    CHECK(peak > 1e-3f);
    ev = ccEv(0, 120, 0);
    peak = renderBlock(e, &ev, 1, frames);
    CHECK(peak < 1e-4f);  // voices silenced this very block
    CHECK(e.lastCcNumber() == 73);  // CC120 never reaches MIDI Learn

    // Immediate follow-up burst is suppressed by the 150 ms guard.
    ev = ccEv(0, 73, 127);
    (void)renderBlock(e, &ev, 1, frames);
    CHECK_NEAR(e.paramMirror(0, 3), 0.0, 1e-6);

    // After the guard window the same CC applies again.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    (void)renderBlock(e, &ev, 1, frames);
    CHECK_NEAR(e.paramMirror(0, 3), 1.0, 1e-6);

    // CC121 (Reset All Controllers) panics the same way and is not learned.
    ev = noteEv(0, 62, 100);
    (void)renderBlock(e, &ev, 1, frames);
    ev = ccEv(0, 121, 0);
    peak = renderBlock(e, &ev, 1, frames);
    CHECK(peak < 1e-4f);
    CHECK(e.lastCcNumber() == 73);
}

TEST(panic_double_stop_guard) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("vapoly"));
    e.setMidiRx(0);
    e.setCcBank(1);

    // Two 0xFC Stops within 500 ms on the shared clock state.
    g_midiClock.stopAt(2000.0);
    g_midiClock.stopAt(2000.2);
    (void)renderBlock(e, nullptr, 0, frames);  // engine polls doubleStopSeq here

    MidiEvent ev = ccEv(0, 73, 127);  // slot 3 = 1.0 if not suppressed
    const float before = e.paramMirror(0, 3);
    (void)renderBlock(e, &ev, 1, frames);
    CHECK_NEAR(e.paramMirror(0, 3), before, 1e-6);

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    (void)renderBlock(e, &ev, 1, frames);
    CHECK_NEAR(e.paramMirror(0, 3), 1.0, 1e-6);
    g_midiClock.active.store(0);
    g_midiClock.bpm.store(0.0);
}

TEST(plaits_pageb_filter_wired) {
    const auto run = [](double cutNorm) {
        PlaitsModule m;
        m.setParam(12, cutNorm);  // Page B CUTOFF (before prepare: seeds smoother)
        m.setParam(15, 1.0);      // VOL 0 dB
        m.prepare(48000.0, 512);
        std::vector<float> L(512, 0.0f), R(512, 0.0f);
        MidiEvent on = noteEv(0, 60, 100);
        float rms = 0.0f;
        for (int b = 0; b < 16; ++b) {
            m.process(&on, 1, nullptr, nullptr, L.data(), R.data(), 512);
            on.b = 0;  // subsequent blocks: retrigger would need NoteOn vel>0
            on.type = MidiEvent::NoteOff;
            if (b == 15) {
                double acc = 0.0;
                for (float v : L) acc += static_cast<double>(v) * v;
                rms = static_cast<float>(std::sqrt(acc / 512.0));
            }
        }
        return rms;
    };
    const float wide = run(1.0);
    const float shut = run(0.0);  // 20 Hz cutoff
    CHECK(wide > 1e-4f);
    CHECK(shut < wide * 0.5f);
}

TEST(midi_clock_tick_count_increments_and_resets) {
    MidiClockState mc;
    CHECK(mc.tickCount.load() == 0);
    mc.onTickAt(1.0);
    CHECK(mc.tickCount.load() == 1);
    mc.onTickAt(1.0 + 60.0 / (120.0 * 24.0));
    CHECK(mc.tickCount.load() == 2);
    mc.start();
    CHECK(mc.tickCount.load() == 0);
    mc.onTickAt(2.0);
    CHECK(mc.tickCount.load() == 1);
}
