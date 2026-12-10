#include "test_util.h"

#include <vector>

#include "AudioEngine.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"
#include "pd/PdModule.h"

using namespace expander;

namespace {

void renderCc(AudioEngine& e, int ch, int cc, int val) {
    const int frames = 64;
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    MidiEvent ev{};
    ev.type = MidiEvent::CC; ev.channel = ch; ev.a = cc; ev.b = val;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
}

}  // namespace

TEST(lfo_tab_syn_focus_routes_to_synth) {
    // (a) ccFocus == 0 (SYN) with the LFO tab active: CC 70..85 must land on
    // SYNTH params, never on LFO params, and never bump lfoCcSeq_.
    registerBuiltinModules();
    AudioEngine e;
    e.prepare(48000.0, 64);
    e.setModule(0, createModule("vapoly"));
    e.setMidiRx(0);
    e.setCcBank(1);
    e.setCcFocus(0);       // SYN pinned
    e.setActiveTab(4);     // LFO tab on screen (engine tab 4)
    e.setChannelLfoParam(0, 0, 0.0);
    e.setChannelLfoParam(0, 8, 0.25);
    const float lfo0 = e.lfoMirror(0, 0);
    const float lfo8 = e.lfoMirror(0, 8);
    const uint32_t seq0 = e.lfoCcSeq();

    renderCc(e, 0, 70, 127);  // would be LFO1 DEST on the LFO tab
    CHECK_NEAR(e.paramMirror(0, 0), 1.0, 1e-6);
    renderCc(e, 0, 78, 127);  // would be LFO2 param 0 on the LFO tab
    CHECK_NEAR(e.paramMirror(0, 8), 1.0, 1e-6);

    CHECK_NEAR(e.lfoMirror(0, 0), lfo0, 1e-6);
    CHECK_NEAR(e.lfoMirror(0, 8), lfo8, 1e-6);
    CHECK(e.lfoCcSeq() == seq0);
    CHECK(e.lfoCcChannel() == -1);
}

TEST(lfo_tab_pickup_blocks_stray_cc) {
    // (b) ccFocus == 1 (SCR), LFO tab active, pickup ON: a mismatched CC78
    // must be blocked before it can overwrite LFO2 or flip the editor page;
    // a value near the current one latches and applies (with channel stored).
    registerBuiltinModules();
    AudioEngine e;
    e.prepare(48000.0, 64);
    e.setModule(0, createModule("vapoly"));
    e.setMidiRx(0);
    e.setCcBank(1);
    e.setCcFocus(1);       // SCREEN
    e.setActiveTab(4);     // LFO tab
    e.setCcPickup(true);
    e.setChannelLfoParam(0, 8, 0.25);  // LFO2 param 0 = 0.25, latch cleared
    const uint32_t seq0 = e.lfoCcSeq();

    renderCc(e, 0, 78, 127);  // n=1.0 vs cur=0.25: stray knob jump -> blocked
    CHECK_NEAR(e.lfoMirror(0, 8), 0.25, 1e-6);
    CHECK(e.lfoCcSeq() == seq0);
    CHECK(e.lfoCcChannel() == -1);

    renderCc(e, 0, 78, 32);   // n=0.252 within pickup window of 0.25 -> applies
    CHECK_NEAR(e.lfoMirror(0, 8), 32.0 / 127.0, 1e-6);
    CHECK(e.lfoCcSeq() == seq0 + 1);
    CHECK(e.lfoCcChannel() == 0);
}

TEST(pd_wave2_is_pdcurve_hint) {
    // (c) WAVE 2 must render through drawPdCurve (editor branches on hint)
    // with the same 8-choice popup data as WAVE 1.
    PdModule pd;
    CHECK(pd.params()[2].hint == WidgetHint::PdCurve);
    CHECK(pd.params()[2].numChoices == 8);
    CHECK(pd.params()[2].choices != nullptr);
    CHECK(pd.params()[1].hint == WidgetHint::PdCurve);
}
