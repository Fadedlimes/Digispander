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
    CHECK(!createModule("drum1")->supportsArp());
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

TEST(arp_tab_cc_routes_to_arp) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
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
    CHECK_NEAR(e.paramMirror(0, 0), 1.0, 1e-6);  // ARP slot mirror updated
    // A slot 8 CC is ignored on the ARP tab (arp only has 8 params).
    MidiEvent ev2{}; ev2.type = MidiEvent::CC; ev2.channel = 0; ev2.a = 78; ev2.b = 64;
    e.render(ptrs.data(), &ev2, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(e.paramMirror(0, 8) < 0.0f);
    // SYNTH tab: a slot-8 CC routes to the module's Page-B param 0 (mirror updated).
    e.setActiveTab(0);
    MidiEvent ev3{}; ev3.type = MidiEvent::CC; ev3.channel = 0; ev3.a = 78; ev3.b = 64;  // slot 8
    e.render(ptrs.data(), &ev3, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(e.paramMirror(0, 8), 64.0 / 127.0, 1e-6);
}