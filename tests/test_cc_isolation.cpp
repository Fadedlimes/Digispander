#include "test_util.h"

#include <vector>

#include "AudioEngine.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"

using namespace expander;

TEST(arp_cc_does_not_clobber_param_mirror) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setMidiRx(0);
    e.setCcFocus(1);     // SCREEN
    e.setActiveTab(0);   // SYNTH

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;

    // SYNTH CC on slot 0 -> paramMirror set, arpMirror stays -1.
    MidiEvent cc{};
    cc.type = MidiEvent::CC;
    cc.channel = 0;
    cc.a = 70;
    cc.b = 100;
    e.render(ptrs.data(), &cc, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(e.paramMirror(0, 0), 100.0 / 127.0, 1e-6);
    CHECK(e.arpMirror(0, 0) < 0.0f);
    const float pm = e.paramMirror(0, 0);

    // ARP tab CC on slot 0 -> arpMirror set, paramMirror UNCHANGED.
    e.setActiveTab(1);  // ARP
    MidiEvent cc2{};
    cc2.type = MidiEvent::CC;
    cc2.channel = 0;
    cc2.a = 70;
    cc2.b = 20;
    e.render(ptrs.data(), &cc2, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(e.arpMirror(0, 0), 20.0 / 127.0, 1e-6);
    CHECK_NEAR(e.paramMirror(0, 0), pm, 1e-6);  // SYNTH mirror untouched
}

TEST(master_scs) {
    AudioEngine e;
    e.prepare(48000.0, 64);
    e.setCcPickup(false);
    e.setMasterFxParam(8, 16.0 / 32.0);  // TRK16 (1..16)
    CHECK(e.masterScSource() == 16);
    e.setMasterFxParam(8, 32.0 / 32.0);  // CH16 (17..32)
    CHECK(e.masterScSource() == 32);
}

TEST(master_cc_updates_master_seq_not_synth) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setMidiRx(0);
    e.setCcFocus(1);     // SCREEN
    e.setActiveTab(3);   // MASTER
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;

    const unsigned int s0 = e.synthCcSeq();
    const unsigned int m0 = e.masterCcSeq();
    MidiEvent cc{};
    cc.type = MidiEvent::CC;
    cc.channel = 0;
    cc.a = 78;  // slot 8 (MASTER Page B)
    cc.b = 64;
    e.render(ptrs.data(), &cc, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(e.masterCcSeq() != m0);  // MASTER seq advanced
    CHECK(e.synthCcSeq() == s0);   // SYNTH seq untouched
    CHECK(e.masterCcSlot() == 8);
}

TEST(ch_note_count_independent) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setModule(1, createModule("tb303"));
    e.setMidiRx(0);

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;

    MidiEvent n0{};
    n0.type = MidiEvent::NoteOn;
    n0.channel = 0;
    n0.a = 60;
    n0.b = 100;
    e.render(ptrs.data(), &n0, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(e.channelNoteCount(0) == 1);
    CHECK(e.channelNoteCount(1) == 0);

    MidiEvent both[2] = {n0, n0};
    both[1].channel = 1;
    both[1].a = 64;
    both[1].b = 90;
    e.render(ptrs.data(), both, 2, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(e.channelNoteCount(0) == 2);
    CHECK(e.channelNoteCount(1) == 1);
}
TEST(cc_panic_resets_notes_without_param_change) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setMidiRx(0);
    e.setCcFocus(1);
    e.setActiveTab(3);  // MASTER
    e.setFocusTrack(1);
    e.setTrackFxParam(0, 0.5);  // track gain
    e.setTrackFxParam(7, 0.5);  // track pan
    e.setChannelParam(0, 2, 0.4);

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;

    const float g0 = e.fxMirror(0);
    const float p0 = e.fxMirror(7);
    const float c0 = e.paramMirror(0, 2);
    for (int cc : {120, 123}) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC;
        ev.channel = 0;
        ev.a = cc;
        ev.b = 0;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    }
    CHECK_NEAR(e.fxMirror(0), g0, 1e-6);   // track gain untouched
    CHECK_NEAR(e.fxMirror(7), p0, 1e-6);   // track pan untouched
    CHECK_NEAR(e.paramMirror(0, 2), c0, 1e-6);  // synth param untouched
}

TEST(cc_pickup_soft_takeover) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("thump"));
    e.setMidiRx(0);
    e.setCcFocus(1);     // SCREEN
    e.setActiveTab(0);   // SYNTH
    e.setCcBank(1);
    e.setChannelParam(0, 15, 1.0);  // VOL = 1.0
    e.setCcPickup(true);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;
    auto cc = [&](int v) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 85; ev.b = v;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    };
    cc(0);   CHECK_NEAR(e.paramMirror(0, 15), 1.0, 1e-6);   // far -> ignored
    cc(64);  CHECK_NEAR(e.paramMirror(0, 15), 1.0, 1e-6);   // still far -> ignored
    cc(124); CHECK_NEAR(e.paramMirror(0, 15), 124.0 / 127.0, 1e-6);  // within 0.04 -> latch
    cc(0);   CHECK_NEAR(e.paramMirror(0, 15), 0.0, 1e-6);   // latched -> 1:1
}

TEST(cc_pickup_disabled_direct) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("thump"));
    e.setMidiRx(0);
    e.setCcFocus(1);
    e.setActiveTab(0);
    e.setCcBank(1);
    e.setChannelParam(0, 15, 1.0);
    e.setCcPickup(false);  // direct jump
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;
    MidiEvent ev{};
    ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 85; ev.b = 0;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(e.paramMirror(0, 15), 0.0, 1e-6);  // immediate jump
}

TEST(cc_pickup_trkfx_and_master_stay_latched) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setMidiRx(0);
    e.setCcFocus(1);
    e.setCcBank(1);
    e.setCcPickup(true);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;

    // TRK FX (tab 2): pick up slot 0 (CC 70), then a large jump stays latched.
    e.setActiveTab(2);
    e.setFocusTrack(0);
    e.setTrackFxParam(0, 1.0);
    auto cc70 = [&](int v) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70; ev.b = v;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    };
    cc70(0);    CHECK_NEAR(e.fxMirror(0), 1.0, 1e-6);          // far -> ignored
    cc70(124);  CHECK_NEAR(e.fxMirror(0), 124.0 / 127.0, 1e-6);  // latch
    cc70(0);    CHECK_NEAR(e.fxMirror(0), 0.0, 1e-6);          // latched -> 1:1 (no re-pickup)

    // MASTER (tab 3): pick up slot 15 (CC 85), then a large jump stays latched.
    e.setActiveTab(3);
    e.setMasterFxParam(15, 1.0);
    auto cc85 = [&](int v) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 85; ev.b = v;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    };
    cc85(0);    CHECK_NEAR(e.masterMirror(15), 1.0, 1e-6);
    cc85(124);  CHECK_NEAR(e.masterMirror(15), 124.0 / 127.0, 1e-6);
    cc85(0);    CHECK_NEAR(e.masterMirror(15), 0.0, 1e-6);     // still latched
}

TEST(trkfx_ignores_cc_slot_ge_8) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setMidiRx(0);
    e.setCcFocus(1);
    e.setCcBank(1);  // CC 70-85
    e.setActiveTab(2);  // TRK FX
    e.setFocusTrack(0);
    e.setTrackFxParam(0, 0.5);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;
    // CC 78..85 map to slot 8..15 -> must be ignored cleanly (no OOB, no crash).
    for (int cc = 78; cc <= 85; ++cc) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = cc; ev.b = 64;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    }
    CHECK_NEAR(e.fxMirror(0), 0.5, 1e-6);  // slot 0 untouched
}

TEST(arp_cc_seq_advances_only_when_applied) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));  // supportsArp
    e.setMidiRx(0);
    e.setCcFocus(1);     // SCREEN
    e.setCcBank(1);      // CC 70-85
    e.setActiveTab(1);   // ARP
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;
    auto cc = [&](int a, int v) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = a; ev.b = v;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    };

    CHECK(e.arpCcSeq() == 0);
    CHECK(e.arpCcChannel() == -1);
    CHECK(e.arpCcSlot() == -1);

    cc(70, 100);  // slot 0 applies
    CHECK(e.arpCcSeq() == 1);
    CHECK(e.arpCcChannel() == 0);
    CHECK(e.arpCcSlot() == 0);
    CHECK_NEAR(e.arpMirror(0, 0), 100.0 / 127.0, 1e-6);

    const unsigned int t0 = e.trackCcSeq();
    const unsigned int s0 = e.synthCcSeq();
    cc(73, 64);  // slot 3 applies
    CHECK(e.arpCcSeq() == 2);
    CHECK(e.arpCcSlot() == 3);
    CHECK(e.trackCcSeq() == t0);   // ARP CC must not bump TRK FX seq
    CHECK(e.synthCcSeq() == s0);   // ... nor SYNTH seq

    cc(78, 64);  // slot 8: out of ARP range -> dropped
    CHECK(e.arpCcSeq() == 2);

    // PKP+ blocked CC must NOT bump arpCcSeq.
    e.setChannelArpParam(0, 0, 1.0);  // mirror = 1.0, latch cleared
    e.setCcPickup(true);              // soft takeover (resets latches)
    const auto pb0 = e.pickupBlockedSeq();
    cc(70, 0);  // far from 1.0 -> pickup-blocked
    CHECK(e.arpCcSeq() == 2);
    CHECK(e.pickupBlockedSeq() != pb0);
    cc(70, 127);  // within pickup window -> latches and applies
    CHECK(e.arpCcSeq() == 3);
    CHECK(e.arpCcSlot() == 0);
    CHECK(e.arpCcChannel() == 0);
}

TEST(track_cc_seq_advances_only_when_applied) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setMidiRx(0);
    e.setCcFocus(1);     // SCREEN
    e.setCcBank(1);      // CC 70-85
    e.setActiveTab(2);   // TRK FX
    e.setFocusTrack(2);  // TRK FX branch targets focusTrack_, NOT ev.channel
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;
    auto cc = [&](int ch, int a, int v) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = ch; ev.a = a; ev.b = v;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    };

    CHECK(e.trackCcSeq() == 0);
    CHECK(e.trackCcTrack() == -1);
    CHECK(e.trackCcSlot() == -1);

    // ev.channel=7 deliberately differs from focusTrack=2: recorded track
    // must be the focusTrack the branch actually acted on.
    cc(7, 72, 100);  // slot 2 applies
    CHECK(e.trackCcSeq() == 1);
    CHECK(e.trackCcTrack() == 2);
    CHECK(e.trackCcSlot() == 2);
    CHECK_NEAR(e.fxMirror(2), 100.0 / 127.0, 1e-6);  // fxMirror uses focusTrack

    const unsigned int a0 = e.arpCcSeq();
    const unsigned int s0 = e.synthCcSeq();
    cc(7, 70, 64);  // slot 0 applies
    CHECK(e.trackCcSeq() == 2);
    CHECK(e.trackCcSlot() == 0);
    CHECK(e.arpCcSeq() == a0);    // TRK FX CC must not bump ARP seq
    CHECK(e.synthCcSeq() == s0);  // ... nor SYNTH seq

    cc(7, 78, 64);  // slot 8: out of TRK FX range -> dropped
    CHECK(e.trackCcSeq() == 2);

    // PKP+ blocked CC must NOT bump trackCcSeq.
    e.setTrackFxParam(2, 1.0);  // focusTrack mirror = 1.0, latch cleared
    e.setCcPickup(true);        // soft takeover (resets latches)
    const auto pb0 = e.pickupBlockedSeq();
    cc(7, 72, 0);  // far from 1.0 -> pickup-blocked
    CHECK(e.trackCcSeq() == 2);
    CHECK(e.pickupBlockedSeq() != pb0);
    cc(7, 72, 127);  // within pickup window -> latches and applies
    CHECK(e.trackCcSeq() == 3);
    CHECK(e.trackCcTrack() == 2);
    CHECK(e.trackCcSlot() == 2);
}
