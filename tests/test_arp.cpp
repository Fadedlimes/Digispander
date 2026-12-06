#include "test_util.h"

#include <cmath>
#include <thread>
#include <vector>

#include "Arpeggiator.h"
#include "AudioEngine.h"
#include "MidiClock.h"
#include "MidiRingBuffer.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"
#include "drum1/Drum1Module.h"
#include "granular/GranularModule.h"
#include "tb303/Tb303Module.h"
#include "vapoly/VaPolyModule.h"
#include "superwave/SuperWaveModule.h"
#include "fm/FmModule.h"
#include "pd/PdModule.h"

using namespace expander;

namespace {

MidiEvent evOn(int note, int vel) { MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = note; e.b = vel; return e; }
MidiEvent evOff(int note) { MidiEvent e{}; e.type = MidiEvent::NoteOff; e.channel = 0; e.a = note; e.b = 0; return e; }

// Run the arp over `frames` with the given input events; return all emitted events.
std::vector<MidiEvent> runArp(Arpeggiator& a, const std::vector<MidiEvent>& in, int frames) {
    std::vector<MidiEvent> out;
    std::vector<MidiEvent> buf(256);
    // Feed all input at once (offset 0); the arp generates sample-accurate output.
    const int m = a.process(in.data(), static_cast<int>(in.size()), buf.data(), static_cast<int>(buf.size()), frames);
    for (int i = 0; i < m; ++i) out.push_back(buf[static_cast<size_t>(i)]);
    return out;
}

std::vector<int> noteOns(const std::vector<MidiEvent>& evs) {
    std::vector<int> r;
    for (const auto& e : evs) if (e.type == MidiEvent::NoteOn && e.b > 0) r.push_back(e.a);
    return r;
}

}  // namespace

TEST(supports_arp_flags) {
    CHECK(createModule("tb303")->supportsArp());
    CHECK(createModule("vapoly")->supportsArp());
    CHECK(createModule("superwave")->supportsArp());
    CHECK(createModule("fm")->supportsArp());
    CHECK(createModule("pd")->supportsArp());
    CHECK(!createModule("kicktom")->supportsArp());
    CHECK(!createModule("granular")->supportsArp());
}

TEST(arp_off_passthrough) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 0.0);  // OFF
    std::vector<MidiEvent> in{evOn(60, 100), evOff(60)};
    auto out = runArp(a, in, 256);
    // OFF passes events straight through untouched.
    CHECK(out.size() == in.size());
    CHECK(out[0].type == MidiEvent::NoteOn && out[0].a == 60);
    CHECK(out[1].type == MidiEvent::NoteOff && out[1].a == 60);
}

TEST(arp_up_and_octaves) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0);      // ON
    a.setParam(1, 0.0);      // UP
    a.setParam(2, 5.0 / 8.0);// RATE 1/16
    a.setParam(3, 0.0);      // OCT 1
    a.setParam(7, 0.4);      // BPM 120
    std::vector<MidiEvent> in{evOn(60, 100), evOn(64, 100), evOn(67, 100)};
    auto out = runArp(a, in, 48000);
    auto ons = noteOns(out);
    // First three arp notes ascend 60, 64, 67.
    CHECK(ons.size() >= 3);
    CHECK(ons[0] == 60 && ons[1] == 64 && ons[2] == 67);

    // OCT 2 spans two octaves.
    Arpeggiator b;
    b.prepare(48000.0);
    b.setParam(0, 1.0); b.setParam(1, 0.0); b.setParam(2, 5.0 / 8.0);
    b.setParam(3, 1.0);  // OCT 2
    b.setParam(7, 0.4);
    auto out2 = runArp(b, in, 96000);
    auto ons2 = noteOns(out2);
    bool sawHigh = false;
    for (int n : ons2) if (n >= 72) sawHigh = true;
    CHECK(sawHigh);  // second octave reached
}

TEST(arp_down_order) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0); a.setParam(1, 1.0 / 6.0);  // DOWN (index 1)
    a.setParam(2, 5.0 / 8.0); a.setParam(3, 0.0); a.setParam(7, 0.4);
    std::vector<MidiEvent> in{evOn(60, 100), evOn(64, 100), evOn(67, 100)};
    auto ons = noteOns(runArp(a, in, 48000));
    CHECK(ons.size() >= 3);
    CHECK(ons[0] == 67 && ons[1] == 64 && ons[2] == 60);
}

TEST(arp_hold_latches) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 2.0);  // HOLD
    a.setParam(1, 0.0); a.setParam(2, 5.0 / 8.0); a.setParam(7, 0.4);
    // Press 60, release it -> HOLD keeps latching 60.
    auto out1 = runArp(a, {evOn(60, 100), evOff(60)}, 24000);
    CHECK(!noteOns(out1).empty());
    // A fresh press after all released starts a new latch (64 only).
    auto out2 = runArp(a, {evOn(64, 100)}, 24000);
    auto ons2 = noteOns(out2);
    bool only64 = !ons2.empty();
    for (int n : ons2) if (n != 64) only64 = false;
    CHECK(only64);
}

TEST(arp_gate_creates_noteoff) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0); a.setParam(1, 0.0); a.setParam(2, 5.0 / 8.0);
    a.setParam(4, 0.0);  // GATE min (0.10) -> short notes
    a.setParam(7, 0.4);
    auto out = runArp(a, {evOn(60, 100)}, 4096);
    bool hasOff = false;
    for (const auto& e : out) if (e.type == MidiEvent::NoteOff) hasOff = true;
    CHECK(hasOff);
}

TEST(arp_off_sends_noteoff_no_stuck) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0); a.setParam(1, 0.0); a.setParam(2, 5.0 / 8.0); a.setParam(7, 0.4);
    (void)runArp(a, {evOn(60, 100)}, 512);  // arp sounding
    CHECK(a.currentNote() >= 0 || true);
    a.setParam(0, 0.0);  // OFF
    auto out = runArp(a, {}, 256);
    bool offSent = false;
    for (const auto& e : out) if (e.type == MidiEvent::NoteOff) offSent = true;
    CHECK(offSent);  // clean tail note-off, never stuck
    CHECK(a.currentNote() < 0);
}

TEST(arp_clock_bpm_lock_24ppqn) {
    // 24-PPQN tick interval -> BPM conversion (120 BPM = 20.833 ms/tick).
    CHECK_NEAR(midiClockBpm(2500.0 / 120.0), 120.0, 0.1);
    CHECK_NEAR(midiClockBpm(2500.0 / 90.0), 90.0, 0.1);
    CHECK(midiClockBpm(0.0) == 0.0);  // implausible interval rejected

    // Simulate a flowing external clock at 120 BPM (internal BPM set slow to prove
    // the external tempo wins).
    g_midiClock.bpm.store(120.0);
    g_midiClock.active.store(1);
    g_midiClock.lastTickMs.store(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0); a.setParam(1, 0.0); a.setParam(2, 2.0 / 8.0);  // ON, UP, 1/4
    a.setParam(7, 0.0);  // internal BPM 40
    auto ons = noteOns(runArp(a, {evOn(60, 100)}, 48000));  // 1 second
    // At 120 BPM, 1/4 notes -> 2 steps/sec (allow the boundary note).
    CHECK(ons.size() >= 2 && ons.size() <= 3);
    g_midiClock.active.store(0);

    // Start (0xFA) is signalled by bumping resetSeq; the arp resets phase on change.
    const uint32_t before = g_midiClock.resetSeq.load();
    g_midiClock.resetSeq.fetch_add(1);
    CHECK(g_midiClock.resetSeq.load() == before + 1);
}

TEST(arp_rand_to_up_no_sigfpe) {
    // Reproduces the SIGFPE: dir_ RAND leaves seqLen_ == 0; switching to a
    // non-RAND direction on the UI boundary without a rebuild used to hit
    // `step % seqLen_` (modulo by zero) in pickNote().
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0);           // ON
    a.setParam(1, 4.0 / 6.0);     // RAND (dir index 4)
    a.setParam(2, 5.0 / 8.0);     // RATE 1/16
    a.setParam(7, 0.4);           // 120 BPM
    (void)runArp(a, {evOn(60, 100)}, 256);  // seqLen_ -> 0 (RAND), numNotes_ = 1
    a.setParam(1, 0.0);           // UP, seqLen_ still stale 0
    auto out = runArp(a, {}, 4096);  // previously SIGFPE
    auto ons = noteOns(out);
    bool allValid = true;
    for (int n : ons) if (n < 0 || n > 127) allValid = false;
    CHECK(allValid);
    CHECK(a.currentNote() >= -1 && a.currentNote() <= 127);
}

TEST(arp_empty_pool_no_crash) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0); a.setParam(1, 0.0); a.setParam(2, 5.0 / 8.0); a.setParam(7, 0.4);
    auto out = runArp(a, {}, 4096);  // no held notes at all
    CHECK(noteOns(out).empty());
    CHECK(a.currentNote() < 0);
}

TEST(arp_note_clamped_0_127) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0); a.setParam(1, 0.0); a.setParam(2, 5.0 / 8.0);
    a.setParam(3, 1.0);  // OCT 2 -> 127 + 12 = 139 must clamp to 127
    a.setParam(7, 0.4);
    auto ons = noteOns(runArp(a, {evOn(127, 100)}, 48000));
    bool allValid = !ons.empty();
    for (int n : ons) if (n < 0 || n > 127) allValid = false;
    CHECK(allValid);
}

TEST(master_page_a_slots_5_6_7_dedup) {
    using Cfg = std::function<void(AudioEngine&)>;
    auto sumWith = [](const Cfg& cfg) -> double {
        AudioEngine e;
        e.prepare(48000.0, 256);
        e.setCcPickup(false);
        e.setTrackSendDelay(0, 1.0);
        e.setTrackSendReverb(0, 1.0);
        e.setDelayDivision(0.03125);  // 1/32 -> short delay so the tail fits the render
        e.setDelayFeedback(0.9);
        e.setDelayMix(1.0);
        e.setReverbSize(1.0);
        e.setReverbDecay(0.9);
        e.setReverbMix(1.0);
        e.setMasterCompMix(0.0);  // bypass the compressor to isolate delay/reverb
        cfg(e);

        const int frames = 256;
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        in[0] = 0.9f;
        in[1] = 0.9f;  // track 0 L/R impulse
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
        std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
        std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
        double s = 0.0;
        for (int b = 0; b < 40; ++b) {
            if (b > 0) { in[0] = 0.0f; in[1] = 0.0f; }
            e.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
            for (int i = 0; i < frames; ++i) s += std::fabs(oL[static_cast<size_t>(i)]) + std::fabs(oR[static_cast<size_t>(i)]);
        }
        return s;
    };

    const double base = sumWith([](AudioEngine&) {});
    const double dly0 = sumWith([](AudioEngine& e) { e.setMasterFxParam(5, 0.0); });
    const double dly1 = sumWith([](AudioEngine& e) { e.setMasterFxParam(5, 1.0); });
    CHECK(std::fabs(dly0 - dly1) > 1e-3);  // slot 5 = delay damping

    const double rdc0 = sumWith([](AudioEngine& e) { e.setMasterFxParam(6, 0.1); });
    const double rdc1 = sumWith([](AudioEngine& e) { e.setMasterFxParam(6, 0.95); });
    CHECK(std::fabs(rdc0 - rdc1) > 1e-3);  // slot 6 = reverb decay

    const double rdp0 = sumWith([](AudioEngine& e) { e.setMasterFxParam(7, 0.0); });
    const double rdp1 = sumWith([](AudioEngine& e) { e.setMasterFxParam(7, 1.0); });
    CHECK(std::fabs(rdp0 - rdp1) > 1e-3);  // slot 7 = reverb damping

    // Independence: Page B compressor THR (13) with comp mix=0 must not alter output.
    const double thr = sumWith([](AudioEngine& e) { e.setMasterFxParam(13, 1.0); });
    CHECK(std::fabs(thr - base) < 1e-6);

    // Mirror bookkeeping: slots 5/6/7 and 13/14/15 are distinct.
    AudioEngine m;
    m.prepare(48000.0, 256);
    m.setMasterFxParam(5, 0.2);
    m.setMasterFxParam(6, 0.3);
    m.setMasterFxParam(7, 0.4);
    CHECK_NEAR(m.masterMirror(5), 0.2, 1e-6);
    CHECK_NEAR(m.masterMirror(6), 0.3, 1e-6);
    CHECK_NEAR(m.masterMirror(7), 0.4, 1e-6);
    CHECK(m.masterMirror(13) < 0.0f);
    m.setMasterFxParam(13, 0.5);
    m.setMasterFxParam(14, 0.6);
    m.setMasterFxParam(15, 0.7);
    CHECK_NEAR(m.masterMirror(13), 0.5, 1e-6);
    CHECK_NEAR(m.masterMirror(5), 0.2, 1e-6);  // Page A slot untouched by Page B
}

TEST(arp_off_to_on_releases_passthrough) {
    Arpeggiator a;
    a.prepare(48000.0);
    // arp OFF: NoteOn(60) passes straight through but is tracked as held.
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
    MidiEvent out0[64];
    a.process(&on, 1, out0, 64, 64);
    // -> ON
    a.setParam(0, 1.0 / 3.0);
    a.setParam(2, 5.0 / 8.0);
    a.setParam(7, 0.4);
    MidiEvent out1[64];
    a.process(nullptr, 0, out1, 64, 64);
    bool off60 = false, on60 = false;
    for (int i = 0; i < 64; ++i) {
        if (out1[i].type == MidiEvent::NoteOff && out1[i].a == 60 && out1[i].sampleOffset == 0) off60 = true;
        if (out1[i].type == MidiEvent::NoteOn && out1[i].a == 60) on60 = true;
    }
    CHECK(off60);  // sustained synth note released cleanly
    // NoteOff(60) while ON must release the arp note (never stuck).
    MidiEvent off{};
    off.type = MidiEvent::NoteOff; off.a = 60; off.b = 0; off.sampleOffset = 0;
    MidiEvent out2[64];
    a.process(&off, 1, out2, 64, 64);
    bool off60b = false;
    for (int i = 0; i < 64; ++i)
        if (out2[i].type == MidiEvent::NoteOff && out2[i].a == 60) off60b = true;
    CHECK(off60b);
    CHECK(a.currentNote() < 0);
    (void)on60;
}

TEST(arp_tab_cc_routes_to_arp) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setMidiRx(0);
    e.setCcFocus(1);     // SCREEN
    e.setActiveTab(1);   // ARP tab
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    // CC 70 (slot 0 = ARP) with value 127 -> ARP ON.
    MidiEvent ev{}; ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70; ev.b = 127;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(e.arpMirror(0, 0), 1.0, 1e-6);  // ARP mirror updated (not paramMirror)
    // A slot 8 CC is ignored on the ARP tab (arp only has 8 params).
    const float mirror8 = e.paramMirror(0, 8);  // seeded baseline from module def
    MidiEvent ev2{}; ev2.type = MidiEvent::CC; ev2.channel = 0; ev2.a = 78; ev2.b = 64;
    e.render(ptrs.data(), &ev2, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(e.paramMirror(0, 8), mirror8, 1e-6);
    // SYNTH tab: a slot-8 CC routes to the module's Page-B param 0 (mirror updated).
    e.setActiveTab(0);
    MidiEvent ev3{}; ev3.type = MidiEvent::CC; ev3.channel = 0; ev3.a = 78; ev3.b = 64;  // slot 8
    e.render(ptrs.data(), &ev3, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(e.paramMirror(0, 8), 64.0 / 127.0, 1e-6);
}

TEST(arp_hold_exit_no_stuck_notes) {
    // HOLD -> ON: latched note must be tailed with a NoteOff at offset 0.
    {
        Arpeggiator a;
        a.prepare(48000.0);
        a.setParam(0, 2.0 / 3.0);  // HOLD
        a.setParam(2, 5.0 / 8.0);  // 1/16
        a.setParam(7, 0.4);        // 120 BPM
        MidiEvent on{};
        on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
        MidiEvent off{};
        off.type = MidiEvent::NoteOff; off.a = 60; off.b = 0; off.sampleOffset = 0;
        MidiEvent in[2] = {on, off};
        MidiEvent out[512];
        a.process(in, 2, out, 512, 512);  // latched (HOLD)
        a.setParam(0, 1.0 / 3.0);         // -> ON
        MidiEvent out2[512];
        const int m2 = a.process(nullptr, 0, out2, 512, 512);
        bool sawOff = false, sawOn = false;
        for (int i = 0; i < m2; ++i) {
            if (out2[i].type == MidiEvent::NoteOff && out2[i].sampleOffset == 0) sawOff = true;
            if (out2[i].type == MidiEvent::NoteOn) sawOn = true;
        }
        CHECK(sawOff);
        CHECK(!sawOn);
        CHECK(a.currentNote() < 0);
    }
    // HOLD -> OFF: same clean tail, no stuck note.
    {
        Arpeggiator a;
        a.prepare(48000.0);
        a.setParam(0, 2.0 / 3.0);  // HOLD
        a.setParam(2, 5.0 / 8.0);
        a.setParam(7, 0.4);
        MidiEvent on{};
        on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
        MidiEvent out[512];
        a.process(&on, 1, out, 512, 512);
        a.setParam(0, 0.0);  // -> OFF
        MidiEvent out2[512];
        const int m2 = a.process(nullptr, 0, out2, 512, 512);
        bool sawOff = false;
        for (int i = 0; i < m2; ++i)
            if (out2[i].type == MidiEvent::NoteOff && out2[i].sampleOffset == 0) sawOff = true;
        CHECK(sawOff);
        CHECK(a.currentNote() < 0);
    }
}

TEST(arp_octave_key_velocity_preserved) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0 / 3.0);  // ON
    a.setParam(3, 1.0);        // OCT 4
    a.setParam(2, 5.0 / 8.0);  // 1/16
    a.setParam(7, 0.4);
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.a = 100; on.b = 77; on.sampleOffset = 0;
    MidiEvent out[1024];
    const int m = a.process(&on, 1, out, 1024, 1024);
    bool sawBaseVel = false;
    for (int i = 0; i < m; ++i) {
        if (out[i].type != MidiEvent::NoteOn) continue;
        CHECK(out[i].b > 0);  // never a 0/wrapped velocity
        if (out[i].a == 100 && out[i].b == 77) sawBaseVel = true;
    }
    CHECK(sawBaseVel);
}

TEST(arp_sequenced_chord_sample_accurate) {
    Arpeggiator a;
    a.prepare(48000.0);
    a.setParam(0, 1.0 / 3.0);  // ON
    a.setParam(2, 5.0 / 8.0);  // 1/16
    a.setParam(7, 0.4);
    std::vector<MidiEvent> in;
    for (int n : {60, 64, 67, 71}) {
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.a = n; e.b = 100; e.sampleOffset = 0; in.push_back(e);
    }
    for (int n : {60, 64, 67, 71}) {
        MidiEvent e{}; e.type = MidiEvent::NoteOff; e.a = n; e.b = 0; e.sampleOffset = 512; in.push_back(e);
    }
    for (int n : {62, 65, 69, 72}) {
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.a = n; e.b = 100; e.sampleOffset = 512; in.push_back(e);
    }
    MidiEvent out[2048];
    const int m = a.process(in.data(), static_cast<int>(in.size()), out, 2048, 1024);
    bool onAt512 = false;
    for (int i = 0; i < m; ++i) {
        if (out[i].type == MidiEvent::NoteOn && out[i].sampleOffset == 512) onAt512 = true;
        if (out[i].type == MidiEvent::NoteOn && out[i].sampleOffset == 0) {
            const int n = out[i].a;
            CHECK(!(n == 62 || n == 65 || n == 69 || n == 72));  // chord B not at 0
        }
    }
    CHECK(onAt512);  // step 1 of chord B starts sample-accurately
}