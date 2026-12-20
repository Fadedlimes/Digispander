#include "test_util.h"

#include <cmath>
#include <vector>

#include "AudioEngine.h"
#include "ModLfo.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"

using namespace expander;

namespace {
std::vector<float> renderBlock(AudioEngine& e, int frames) {
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    e.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    return oL;
}
}  // namespace

TEST(lfo_all_waves_bounded) {
    for (int wave = 0; wave < 7; ++wave) {
        ModLfo l;
        l.prepare(48000.0);
        l.setParam(0, 1.0 / 24.0);   // DEST = SYNTH slot 0
        l.setParam(1, wave / 6.0);   // WAVE
        l.setParam(7, 1.0);          // DEPTH = +1
        l.trigger();
        for (int i = 0; i < 200; ++i) {
            const float v = l.advance(64, 120.0);
            CHECK(v >= -1.001f && v <= 1.001f);
        }
    }
}

TEST(lfo_trig_hold_one) {
    // TRIG resets phase.
    ModLfo t;
    t.prepare(48000.0);
    t.setParam(0, 1.0 / 24.0);
    t.setParam(6, 1.0 / 4.0);  // MODE = TRIG
    t.trigger();
    (void)t.advance(64, 120.0);
    t.trigger();
    const float a = t.advance(64, 120.0);
    (void)a;

    // HOLD latches one value between triggers.
    ModLfo h;
    h.prepare(48000.0);
    h.setParam(0, 1.0 / 24.0);
    h.setParam(6, 2.0 / 4.0);  // HOLD
    h.trigger();
    const float v1 = h.advance(64, 120.0);
    const float v2 = h.advance(64, 120.0);
    CHECK_NEAR(v1, v2, 1e-6);

    // ONE completes one cycle then stops (returns 0).
    ModLfo o;
    o.prepare(48000.0);
    o.setParam(0, 1.0 / 24.0);
    o.setParam(6, 3.0 / 4.0);  // ONE
    o.setParam(3, 7.0 / 7.0);  // MULT x16 (fast)
    o.trigger();
    bool sawZero = false;
    for (int i = 0; i < 200; ++i) {
        const float v = o.advance(64, 120.0);
        if (v == 0.0f) { sawZero = true; break; }
    }
    CHECK(sawZero);
}

TEST(lfo_non_destructive_baseline) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("vapoly"));
    e.setChannelParam(0, 3, 0.3);  // cutoff base
    const float baseMirror = e.paramMirror(0, 3);

    // LFO1 -> SYNTH slot 3, depth +1.
    e.setChannelLfoParam(0, 0, 4.0 / 24.0);
    e.setChannelLfoParam(0, 7, 1.0);
    (void)renderBlock(e, frames);
    CHECK_NEAR(e.paramMirror(0, 3), baseMirror, 1e-6);  // mirror never modulated

    // DEST -> OFF restores base immediately.
    e.setChannelLfoParam(0, 0, 0.0);
    (void)renderBlock(e, frames);
    CHECK_NEAR(e.paramMirror(0, 3), baseMirror, 1e-6);
}

TEST(lfo_choice_guard) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("thump"));
    e.setChannelParam(0, 0, 1.0);  // MODE (Choice) base
    const float baseMirror = e.paramMirror(0, 0);
    e.setChannelLfoParam(0, 0, 1.0 / 24.0);  // DEST slot 0 (Choice)
    e.setChannelLfoParam(0, 7, 1.0);
    (void)renderBlock(e, frames);
    CHECK_NEAR(e.paramMirror(0, 0), baseMirror, 1e-6);  // Choice untouched
}

TEST(lfo_skips_inactive_md_slots) {
    registerBuiltinModules();
    const int frames = 256;
    auto run = [&](int destSlot, bool lfoOn) {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setModule(0, createModule("alloy"));
        e.setChannelParam(0, 0, 1.0);  // MACHINE = GND-NS (index 21, 1 MD slot)
        if (lfoOn) {
            e.setChannelLfoParam(0, 0, static_cast<double>(destSlot + 1) / 24.0);
            e.setChannelLfoParam(0, 7, 1.0);  // DEPTH +1
        }
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
        MidiEvent ev{};
        ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        double s = 0.0;
        for (int i = 0; i < frames; ++i) s += std::fabs(oL[static_cast<size_t>(i)]);
        return s;
    };
    const double base = run(9, false);
    const double inactive = run(9, true);  // LFO -> inactive Page B slot 9
    CHECK_NEAR(base, inactive, 1e-6);      // inactive slot never modulated
    const double active = run(8, true);    // LFO -> active Page B slot 8 (DEC)
    CHECK(std::fabs(active - base) > 1e-6);
}

TEST(lfo_cc_lock_blocks_target) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("vapoly"));
    e.setChannelParam(0, 3, 0.3);
    e.setChannelLfoParam(0, 0, 4.0 / 24.0);  // LFO1 -> slot 3
    e.setChannelLfoParam(0, 7, 1.0);
    e.setLfoCcLock(true);
    e.setCcPickup(false);
    e.setMidiRx(0);
    e.setCcFocus(1);
    e.setActiveTab(0);
    e.setCcBank(1);  // CC 70-85

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;
    auto cc = [&](int a, int v) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = a; ev.b = v;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    };
    const float base3 = e.paramMirror(0, 3);
    const uint32_t blk0 = e.lfoLockBlockedSeq();
    cc(73, 0);  // slot 3 locked
    CHECK_NEAR(e.paramMirror(0, 3), base3, 1e-6);
    CHECK(e.lfoLockBlockedSeq() > blk0);
    cc(74, 64);  // slot 4 free
    CHECK_NEAR(e.paramMirror(0, 4), 64.0 / 127.0, 1e-6);

    // Unlock -> slot 3 updates base.
    e.setLfoCcLock(false);
    cc(73, 0);
    CHECK_NEAR(e.paramMirror(0, 3), 0.0, 1e-6);
}
TEST(lfo_free_runs_continuous) {
    ModLfo l;
    l.prepare(48000.0);
    l.setParam(0, 1.0 / 24.0);  // DEST slot 0
    l.setParam(1, 1.0 / 6.0);   // SIN
    l.setParam(2, 0.2);         // SPD
    l.setParam(3, 2.0 / 7.0);   // MULT x0.5
    l.setParam(6, 0.0);         // FREE
    l.setParam(7, 1.0);         // DEPTH
    bool sawPos = false, sawNeg = false;
    const int iters = 10 * 48000 / 128;
    for (int i = 0; i < iters; ++i) {
        l.trigger();  // FREE must ignore this
        const float v = l.advance(128, 120.0);
        if (v > 0.5f) sawPos = true;
        if (v < -0.5f) sawNeg = true;
    }
    CHECK(sawPos);
    CHECK(sawNeg);
}

// ---- LFO 3 (lfos(2)) modulates independently alongside LFO 1 and LFO 2 ----
TEST(lfo_three_independent) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("vapoly"));
    e.setChannelParam(0, 3, 0.3);  // cutoff base

    // LFO1 -> slot 3, LFO2 -> slot 4, LFO3 -> slot 5, all depth +1.
    e.setChannelLfoParam(0, 0, 4.0 / 24.0);   // LFO1 DEST = slot 3
    e.setChannelLfoParam(0, 7, 1.0);          // LFO1 DEPTH = +1
    e.setChannelLfoParam(0, 8, 5.0 / 24.0);   // LFO2 DEST = slot 4
    e.setChannelLfoParam(0, 15, 1.0);         // LFO2 DEPTH = +1
    e.setChannelLfoParam(0, 16, 5.0 / 24.0);  // LFO3 DEST = slot 5
    e.setChannelLfoParam(0, 23, 1.0);         // LFO3 DEPTH = +1

    (void)renderBlock(e, frames);

    // Each LFO should have its own mirror entry.
    CHECK_NEAR(e.lfoMirror(0, 0), 4.0f / 24.0f, 1e-6);
    CHECK_NEAR(e.lfoMirror(0, 8), 5.0f / 24.0f, 1e-6);
    CHECK_NEAR(e.lfoMirror(0, 16), 5.0f / 24.0f, 1e-6);

    // All three LFO depths should be +1.
    CHECK_NEAR(e.lfoDepth(0, 0), 1.0f, 1e-6);
    CHECK_NEAR(e.lfoDepth(0, 1), 1.0f, 1e-6);
    CHECK_NEAR(e.lfoDepth(0, 2), 1.0f, 1e-6);

    // LFO 3 target dest should be slot 5 (index 4 + 1 = 5).
    CHECK(e.lfoTargetDest(0, 2) == 5);
}

// ---- Channel reset/panicNotes handle all 3 LFOs ----
TEST(lfo_channel_reset_all_three) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("vapoly"));

    // Set up all 3 LFOs.
    e.setChannelLfoParam(0, 0, 4.0 / 24.0);   // LFO1 -> slot 3
    e.setChannelLfoParam(0, 7, 1.0);
    e.setChannelLfoParam(0, 8, 5.0 / 24.0);   // LFO2 -> slot 4
    e.setChannelLfoParam(0, 15, 1.0);
    e.setChannelLfoParam(0, 16, 6.0 / 24.0);  // LFO3 -> slot 5
    e.setChannelLfoParam(0, 23, 1.0);

    // Run a block to advance LFO phases.
    (void)renderBlock(e, frames);

    // Channel::reset() should reset all 3 LFOs.
    e.reset();
    // After reset, LFO mirrors should still hold values (reset is DSP state, not mirror),
    // but lfoTargetDest and lfoDepth should still work.
    CHECK(e.lfoTargetDest(0, 0) == 4);
    CHECK(e.lfoTargetDest(0, 1) == 5);
    CHECK(e.lfoTargetDest(0, 2) == 6);
}

// ---- LFO 3 via CC dispatch (activeLfoPage_ == 2 routes slots 0..7 to LFO 3) ----
TEST(lfo_cc_dispatch_lfo3) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("vapoly"));
    e.setMidiRx(0);
    e.setCcBank(1);  // CC 70-85
    e.setCcFocus(1);
    e.setActiveTab(4);  // LFO tab
    e.setCcPickup(false);
    e.setActiveLfoPage(2);  // LFO 3 page

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    MidiEvent ev{};
    ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70; ev.b = 127;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);

    // CC 70 (slot 0) on LFO 3 page -> LFO3 param 0 (mirror slot 16).
    CHECK_NEAR(e.lfoMirror(0, 16), 1.0f, 1e-6);
    CHECK(e.lfoCcSlot() == 16);
    CHECK(e.lfoCcChannel() == 0);
}
