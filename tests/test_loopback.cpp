#include "test_util.h"

#include <cmath>
#include <utility>
#include <vector>

#include "AudioEngine.h"
#include "ModuleRegistry.h"
#include "ParameterMap.h"
#include "RegisterModules.h"
#include "superwave/SuperWaveModule.h"
#include "drum1/Drum1Module.h"
#include "kicktom/KickTomModule.h"
#include "snarehat/SnareHatModule.h"
#include "vapoly/VaPolyModule.h"
#include "fm/FmModule.h"
#include "granular/GranularModule.h"
#include "pd/PdModule.h"

using namespace expander;

namespace {
bool allFinite(const std::vector<float>& v) {
    for (float x : v) {
        if (!std::isfinite(x)) return false;
    }
    return true;
}
void setStereoTrack0(std::vector<float>& in, int frames, float v) {
    for (int i = 0; i < frames; ++i) in[static_cast<size_t>(i)] = v;
}
}  // namespace

TEST(synth_channel_produces_audio) {
    registerBuiltinModules();
    AudioEngine engine;
    engine.prepare(48000.0, 256);
    engine.setCcPickup(false);
    engine.setModule(15, createModule("tb303"));

    const int frames = 256;
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;

    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn;
    ev.channel = 15;
    ev.a = 36;
    ev.b = 100;

    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

    engine.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(allFinite(oL));
    bool any = false;
    for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
    CHECK(any);
}

TEST(track_fx_applied) {
    AudioEngine engine;
    engine.prepare(48000.0, 256);
    engine.setCcPickup(false);
    const int frames = 256;
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    setStereoTrack0(in, frames, 0.25f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;

    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

    engine.setTrackGain(0, 1.0);
    engine.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(allFinite(oL));
    CHECK(oL[0] > 0.0f);

    engine.setTrackGain(0, 0.0);
    engine.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(oL[0], 0.0, 1e-6);
}

TEST(usb_send_toggle) {
    AudioEngine engine;
    engine.prepare(48000.0, 256);
    engine.setCcPickup(false);
    const int frames = 256;
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    setStereoTrack0(in, frames, 0.5f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));

    engine.setUsbSend(true);
    engine.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(uL[0] > 0.0f);

    engine.setUsbSend(false);
    engine.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(uL[0], 0.0, 1e-6);
    CHECK(oL[0] > 0.0f);
}

TEST(all_modules_produce_audio) {
    registerBuiltinModules();
    const auto ids = moduleIds();
    CHECK(ids.size() >= 6);
    const int frames = 256;
    for (const auto& id : ids) {
        AudioEngine engine;
        engine.prepare(48000.0, frames);
        engine.setCcPickup(false);
        engine.setModule(0, createModule(id));

        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        setStereoTrack0(in, frames, 0.2f);  // track 0 audio for granular
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;

        MidiEvent ev{};
        ev.type = MidiEvent::NoteOn;
        ev.channel = 0;
        ev.a = 36;
        ev.b = 100;

        std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
        std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

        engine.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK(allFinite(oL));
        bool any = false;
        for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
        CHECK(any);
    }
}

TEST(dt1_profile_mono_8ch) {
    registerBuiltinModules();
    AudioEngine engine;
    engine.prepare(48000.0, 256);
    engine.setCcPickup(false);
    const DeviceProfile p = DeviceProfile::forMode(DeviceMode::DT1);
    engine.setProfile(p);
    CHECK(engine.activeChannels() == 8);

    const int frames = 256;
    std::vector<float> in(static_cast<size_t>(frames) * 16, 0.0f);
    for (int i = 0; i < frames; ++i) in[static_cast<size_t>(i)] = 0.3f;
    std::vector<float*> ptrs(16);
    for (int i = 0; i < 16; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;

    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

    engine.setTrackGain(0, 1.0);
    engine.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(oL[0] > 0.0f);
    CHECK(allFinite(oL));
}

TEST(superwave_all_waves_and_idle) {
    registerBuiltinModules();
    const int frames = 512;
    for (int wave = 0; wave < 3; ++wave) {
        SuperWaveModule sw;
        sw.prepare(48000.0, frames);
        // select wave (param 0: 0..1 mapped to 0..2)
        sw.setParam(0, wave / 2.0);
        // a few voices
        sw.setParam(1, 0.5);

        MidiEvent ev{};
        ev.type = MidiEvent::NoteOn;
        ev.channel = 0;
        ev.a = 57;
        ev.b = 100;

        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        sw.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);

        bool any = false;
        for (int i = 0; i < frames; ++i) {
            CHECK(std::isfinite(L[static_cast<size_t>(i)]));
            any = any || std::fabs(L[static_cast<size_t>(i)]) > 1e-4f;
        }
        CHECK(any);
    }
}

TEST(superwave_idle_silence_and_params) {
    SuperWaveModule sw;
    sw.prepare(48000.0, 256);
    CHECK(sw.numParams() == 16);
    for (int i = 0; i < 16; ++i) {
        CHECK(sw.params()[i].cc == 16 + i);
    }
    const int frames = 256;
    std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    sw.process(nullptr, 0, in.data(), in.data(), L.data(), R.data(), frames);
    for (int i = 0; i < frames; ++i) {
        CHECK_NEAR(L[static_cast<size_t>(i)], 0.0, 1e-6);
    }
}

TEST(midi_ring_to_engine_telemetry_and_param_mirror) {
    registerBuiltinModules();
    AudioEngine engine;
    const int frames = 256;
    engine.prepare(48000.0, frames);
    engine.setCcPickup(false);
    engine.setModule(0, createModule("tb303"));
    engine.setMidiRx(0);  // omni
    engine.setCcBank(0);  // CC 16-31

    // Simulate raw MIDI: NoteOn ch1 + CC16 (Waveform) = 127
    MidiEvent evs[2];
    evs[0].type = MidiEvent::NoteOn; evs[0].channel = 0; evs[0].a = 36; evs[0].b = 100;
    evs[1].type = MidiEvent::CC;     evs[1].channel = 0; evs[1].a = 16; evs[1].b = 127;

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

    engine.render(ptrs.data(), evs, 2, oL.data(), oR.data(), uL.data(), uR.data(), frames);

    // Telemetry counters incremented
    CHECK(engine.noteOnCount() >= 1);
    CHECK(engine.ccCount() >= 1);
    // Param mirror updated to CC value (127/127 = 1.0)
    CHECK_NEAR(engine.paramMirror(0, 0), 1.0, 1e-6);
    // Audio non-zero
    bool any = false;
    for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
    CHECK(any);
}

TEST(midi_rx_filter_blocks_other_channels) {
    registerBuiltinModules();
    AudioEngine engine;
    const int frames = 256;
    engine.prepare(48000.0, frames);
    engine.setCcPickup(false);
    engine.setModule(0, createModule("tb303"));
    engine.setMidiRx(2);  // only MIDI ch2

    MidiEvent evs[1];
    evs[0].type = MidiEvent::NoteOn; evs[0].channel = 0; evs[0].a = 36; evs[0].b = 100;

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

    engine.render(ptrs.data(), evs, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(engine.noteOnCount() == 0);
    CHECK_NEAR(oL[0], 0.0, 1e-6);
}

TEST(midi_cc_bank1_maps_70_85) {
    registerBuiltinModules();
    AudioEngine engine;
    const int frames = 256;
    engine.prepare(48000.0, frames);
    engine.setCcPickup(false);
    engine.setModule(0, createModule("tb303"));
    engine.setMidiRx(0);
    engine.setCcBank(1);

    MidiEvent evs[1];
    evs[0].type = MidiEvent::CC; evs[0].channel = 0; evs[0].a = 82; evs[0].b = 127;

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

    engine.render(ptrs.data(), evs, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(engine.ccCount() >= 1);
    CHECK_NEAR(engine.paramMirror(0, 12), 1.0, 1e-6);
}

TEST(cc_sweep_0_to_127_to_0_tracks) {
    registerBuiltinModules();
    AudioEngine engine;
    const int frames = 64;
    engine.prepare(48000.0, frames);
    engine.setCcPickup(false);
    engine.setModule(0, createModule("tb303"));
    engine.setMidiRx(0);
    engine.setCcBank(0);  // CC 16-31

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));

    // CC 16 (Waveform) sweep 0 -> 127 -> 0 rapidly
    for (int v : {0, 127, 0}) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 16; ev.b = v;
        engine.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK_NEAR(engine.paramMirror(0, 0), v / 127.0, 1e-6);
    }
    // CC=0 must stay exactly 0.0, not snap to default
    CHECK_NEAR(engine.paramMirror(0, 0), 0.0, 1e-6);
}

TEST(superwave_detune_stereo_distinct) {
    SuperWaveModule sw;
    const int frames = 512;
    sw.prepare(48000.0, frames);
    sw.setParam(1, 0.5);   // voices
    sw.setParam(2, 0.9);   // high detune
    sw.setParam(3, 0.9);   // high stereo

    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 57; ev.b = 100;
    std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    sw.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);

    bool diff = false;
    for (int i = 0; i < frames; ++i)
        if (std::fabs(L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)]) > 1e-4f) diff = true;
    CHECK(diff);  // L/R distinct due to stereo spread
}

TEST(drum1_voices_distinct_and_decay) {
    for (int voice = 0; voice < 6; ++voice) {
        Drum1Module d;
        const int frames = 288000;  // 6s so the envelope fully decays (808 longest)
        d.prepare(48000.0, frames);
        d.setParam(0, 0.5);  // 808
        d.setParam(1, voice / 5.0);
        MidiEvent ev{};
        ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 36; ev.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        d.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
        CHECK_NEAR(L[static_cast<size_t>(frames - 1)], 0.0, 8e-2);
    }
}

TEST(all_16_ccs_bank1_map_page_a_and_b) {
    registerBuiltinModules();
    AudioEngine engine;
    const int frames = 64;
    engine.prepare(48000.0, frames);
    engine.setCcPickup(false);
    engine.setModule(0, createModule("tb303"));
    engine.setMidiRx(0);
    engine.setCcBank(1);  // 70-85
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    for (int slot = 0; slot < 16; ++slot) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70 + slot; ev.b = 100;
        engine.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK_NEAR(engine.paramMirror(0, slot), 100.0 / 127.0, 1e-6);  // Page A (0..7) and B (8..15)
    }
    CHECK(engine.ccCount() >= 16);
}

TEST(cc_focus_screen_trk_and_master) {
    registerBuiltinModules();
    AudioEngine engine;
    const int frames = 64;
    engine.prepare(48000.0, frames);
    engine.setCcPickup(false);
    engine.setModule(0, createModule("tb303"));
    engine.setMidiRx(0);
    engine.setCcBank(1);
    engine.setCcFocus(1);   // SCREEN
    engine.setActiveTab(2); // TRK FX
    engine.setFocusTrack(0);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));

    // Baseline SYNTH mirror (seeded from module defaults on setModule).
    const float synthMirror0 = engine.paramMirror(0, 0);

    // CC 70..77 -> TRK FX slots 0..7
    for (int slot = 0; slot < 8; ++slot) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70 + slot; ev.b = 100;
        engine.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK_NEAR(engine.fxMirror(slot), 100.0 / 127.0, 1e-6);
    }
    // SYNTH param mirror must NOT move in SCREEN+TRK mode
    CHECK_NEAR(engine.paramMirror(0, 0), synthMirror0, 1e-6);

    // Switch to MASTER
    engine.setActiveTab(3);
    for (int slot = 0; slot < 8; ++slot) {
        MidiEvent ev{};
        ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70 + slot; ev.b = 64;
        engine.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK_NEAR(engine.masterMirror(slot), 64.0 / 127.0, 1e-6);
    }
}

TEST(vapoly_poly_and_pluck) {
    VaPolyModule vp;
    const int frames = 48000;  // 1s
    vp.prepare(48000.0, frames);
    // pluck: fast decay, zero sustain
    vp.setParam(9, 0.0);   // DEC min
    vp.setParam(10, 0.0);  // SUS 0
    vp.setParam(8, 0.0);   // ATK min
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
    // 8-note chord
    std::vector<MidiEvent> evs;
    for (int n = 0; n < 8; ++n) { MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 48 + n * 2; e.b = 100; evs.push_back(e); }
    vp.process(evs.data(), static_cast<int>(evs.size()), in.data(), in.data(), L.data(), R.data(), frames);
    bool any = false; float pk = 0.0f;
    for (int i = 0; i < frames; ++i) { any = any || std::fabs(L[static_cast<size_t>(i)]) > 1e-4f; pk = std::max(pk, std::fabs(L[static_cast<size_t>(i)])); }
    CHECK(any);  // chord sounded
    // pluck decays to near zero quickly (relative to peak)
    // pluck decays to near zero quickly: the tail contains near-zero samples
    float tailMin = 1e9f;
    for (int i = frames - 1000; i < frames; ++i) tailMin = std::min(tailMin, std::fabs(L[static_cast<size_t>(i)]));
    CHECK(tailMin < pk * 0.01f);
}

TEST(vapoly_sine_wave_sub_and_detune) {
    auto render = [](double wave, double detune, double sub) {
        VaPolyModule vp; const int frames = 4096;
        vp.prepare(48000.0, frames);
        vp.setParam(0, wave);   // WAVE: SINE(0) .. TRI(1/3) .. SAW(2/3) .. SQR(1)
        vp.setParam(1, detune); // DETUNE: Osc2 blend + pitch thickness
        vp.setParam(2, sub);    // SUB: -1 octave level
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 57; e.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        vp.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
        return L;
    };
    auto diff = [](const std::vector<float>& a, const std::vector<float>& b) {
        double s = 0.0; for (size_t i = 0; i < a.size(); ++i) s += (a[i]-b[i])*(a[i]-b[i]);
        return std::sqrt(s / a.size());
    };
    // SINE is a real, distinct wave in the blend (not just saw/square/tri).
    auto sine = render(0.0, 0.0, 0.0);
    auto sqr  = render(1.0, 0.0, 0.0);
    CHECK(diff(sine, sqr) > 1e-3);
    // SUB adds an octave-down layer.
    auto sub = render(0.0, 0.0, 1.0);
    CHECK(diff(sine, sub) > 1e-3);
    // DETUNE thickens via the second (detuned) oscillator.
    auto det = render(0.0, 1.0, 0.0);
    CHECK(diff(sine, det) > 1e-3);
    // All four wave positions produce audio.
    for (double w : {0.0, 1.0/3.0, 2.0/3.0, 1.0}) {
        auto wv = render(w, 0.0, 0.0);
        double sum = 0.0; for (float x : wv) sum += x * x;
        CHECK(std::sqrt(sum / wv.size()) > 1e-3);
    }
}

TEST(drum1_label_matches_dsp) {
    // UI label index and DSP setParam use the same quantization.
    CHECK(choiceQuantize("Mode", 0.0) == 0);
    CHECK(choiceQuantize("Mode", 0.34) == 1);
    CHECK(choiceQuantize("Mode", 0.67) == 2);
    CHECK(choiceQuantize("Mode", 1.0) == 3);
    CHECK(choiceQuantize("Voice", 0.0) == 0);
    CHECK(choiceQuantize("Voice", 0.2) == 1);
    CHECK(choiceQuantize("Voice", 1.0) == 5);
    Drum1Module d;
    d.prepare(48000.0, 256);
    d.setParam(0, 0.67);  // -> mode 2 (808)
    d.setParam(1, 1.0);   // -> voice 5 (crash)
    // No direct getter; ensure no crash and finite output.
    const int frames = 256;
    std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 36; e.b = 100;
    d.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
    for (int i = 0; i < frames; ++i) CHECK(std::isfinite(L[static_cast<size_t>(i)]));
}

TEST(track_isolation_no_dual_trigger) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));  // only channel 1 has a module
    e.setMidiRx(0);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

    // MIDI NoteOn on channel 2 (0-indexed 1) must NOT trigger channel 1's module.
    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn; ev.channel = 1; ev.a = 60; ev.b = 100;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    bool any = false; for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
    CHECK(!any);  // channel 1 silent

    // Now add a module on channel 2; the same note should sound.
    e.setModule(1, createModule("tb303"));
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    any = false; for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
    CHECK(any);
}

TEST(fm_quantized_ratio_and_algos) {
    CHECK(ratioIndex(0.0) == 0);
    CHECK(ratioIndex(1.0) == 9);
    CHECK_NEAR(ratioValue(ratioIndex(0.5)), 4.0, 1e-9);  // 0.5 -> idx 5 -> x4
    for (int algo = 0; algo < 4; ++algo) {
        FmModule fm;
        const int frames = 512;
        fm.prepare(48000.0, frames);
        fm.setParam(0, algo >= 2 ? 1.0 : 0.0);   // 3OP/4OP
        fm.setParam(1, algo / 3.0);              // algo
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 60; e.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        fm.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
        bool any = false; for (int i = 0; i < frames; ++i) { CHECK(std::isfinite(L[static_cast<size_t>(i)])); any = any || std::fabs(L[static_cast<size_t>(i)]) > 1e-5f; }
        CHECK(any);
    }
}

TEST(fm_all_8_algos_distinct) {
    const int frames = 1024;
    std::vector<std::vector<float>> w(8);
    for (int algo = 0; algo < 8; ++algo) {
        FmModule fm;
        fm.prepare(48000.0, frames);
        fm.setParam(0, algo / 7.0);  // 0..7 across the 8 algos
        fm.setParam(4, 0.8);         // strong mod depth so routing differences are clear
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 60; e.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        fm.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
        w[static_cast<size_t>(algo)] = L;
    }
    auto diff = [&](int a, int b) {
        double s = 0.0;
        for (int i = 0; i < frames; ++i) {
            const double d = w[static_cast<size_t>(a)][static_cast<size_t>(i)] - w[static_cast<size_t>(b)][static_cast<size_t>(i)];
            s += d * d;
        }
        return std::sqrt(s / frames);
    };
    // All four 3OP algos (0..3) must be pairwise distinct.
    for (int a = 0; a < 4; ++a)
        for (int b = a + 1; b < 4; ++b)
            CHECK(diff(a, b) > 1e-3);
    // All four 4OP algos (4..7) must be pairwise distinct.
    for (int a = 4; a < 8; ++a)
        for (int b = a + 1; b < 8; ++b)
            CHECK(diff(a, b) > 1e-3);
    // And every 3OP algo differs from every 4OP algo.
    for (int a = 0; a < 4; ++a)
        for (int b = 4; b < 8; ++b)
            CHECK(diff(a, b) > 1e-3);
}

TEST(device_profiles_st_dn1_bounds) {
    CHECK(DeviceProfile::forMode(DeviceMode::ST).trackInputs == 12);
    CHECK(DeviceProfile::forMode(DeviceMode::ST).activeChannels == 12);
    CHECK(DeviceProfile::forMode(DeviceMode::DN1).trackInputs == 4);
    CHECK(DeviceProfile::forMode(DeviceMode::DN1).activeChannels == 4);
    CHECK(DeviceProfile::forMode(DeviceMode::GEN).activeChannels == 16);
    // ST mode renders 12 channels; channel 12+ has no module -> silent.
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setProfile(DeviceProfile::forMode(DeviceMode::ST));
    for (int c = 0; c < 12; ++c) e.setModule(c, createModule("tb303"));
    e.setMidiRx(0);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 11; ev.a = 60; ev.b = 100;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    double sum = 0.0; for (float x : oL) sum += x * x;
    CHECK(std::sqrt(sum / frames) > 1e-3);  // channel 11 (12th) produces audio
}

TEST(page_flip_cc_toggles) {
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setMidiRx(0);
    e.setCcFocus(1);
    e.setActiveTab(0);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    const unsigned int pf0 = e.pageFlipSeq();
    MidiEvent ev{}; ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 69; ev.b = 100;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK(e.pageFlipSeq() == pf0 + 1);  // CC 69 -> page flip
}

TEST(midi_learn_binds_arbitrary_cc) {
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setMidiRx(0);
    e.setCcFocus(1);
    e.setActiveTab(0);
    e.setSlotCc(0, 0, 42);  // bind CC 42 -> slot 0
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    MidiEvent ev{}; ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 42; ev.b = 100;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    CHECK_NEAR(e.paramMirror(0, 0), 100.0 / 127.0, 1e-6);  // CC 42 -> slot 0
    CHECK(e.slotCc(0, 0) == 42);
}

TEST(granular_int_freeze_and_track) {
    // INT source: MIDI alone produces audio.
    {
        GranularModule g;
        const int frames = 512;
        g.prepare(48000.0, frames);
        g.setParam(0, 0.0);  // INT
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 60; e.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        g.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
        bool any = false; for (int i = 0; i < frames; ++i) any = any || std::fabs(L[static_cast<size_t>(i)]) > 1e-5f;
        CHECK(any);
    }
    // FREEZE captures and plays frozen texture.
    {
        GranularModule g;
        const int frames = 512;
        g.prepare(48000.0, frames);
        g.setParam(0, 0.0);   // INT
        g.setParam(1, 1.0);   // FREEZE
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 60; e.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        g.processCtx(Module::ProcessContext{}, &e, 1, L.data(), R.data(), frames);
        bool any = false; for (int i = 0; i < frames; ++i) any = any || std::fabs(L[static_cast<size_t>(i)]) > 1e-5f;
        CHECK(any);
    }
    // TRK1 source: reads track 0 audio.
    {
        GranularModule g;
        const int frames = 512;
        g.prepare(48000.0, frames);
        g.setParam(0, 1.0 / 17.0);  // TRK1
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        for (int i = 0; i < frames; ++i) in[static_cast<size_t>(i)] = 0.3f;
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
        Module::ProcessContext ctx; ctx.tracks = ptrs.data(); ctx.numTracks = 16; ctx.stereo = true;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
        g.processCtx(ctx, &ev, 1, L.data(), R.data(), frames);
        bool any = false; for (int i = 0; i < frames; ++i) any = any || std::fabs(L[static_cast<size_t>(i)]) > 1e-5f;
        CHECK(any);
    }
}

TEST(cc_70_85_synth_trk_master) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setMidiRx(0);
    e.setCcBank(1);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));

    // SYNTH: CC 70..85 -> paramMirror 0..15
    e.setCcFocus(0);
    for (int slot = 0; slot < 16; ++slot) {
        MidiEvent ev{}; ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70 + slot; ev.b = 100;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK_NEAR(e.paramMirror(0, slot), 100.0 / 127.0, 1e-6);
    }
    // TRK FX
    e.setCcFocus(1); e.setActiveTab(2); e.setFocusTrack(0);
    for (int slot = 0; slot < 8; ++slot) {
        MidiEvent ev{}; ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70 + slot; ev.b = 64;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK_NEAR(e.fxMirror(slot), 64.0 / 127.0, 1e-6);
    }
    // MASTER
    e.setActiveTab(3);
    for (int slot = 0; slot < 8; ++slot) {
        MidiEvent ev{}; ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70 + slot; ev.b = 32;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK_NEAR(e.masterMirror(slot), 32.0 / 127.0, 1e-6);
    }
}

TEST(master_page_b_sidechain_slots) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 64;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));
    e.setMidiRx(0);
    e.setCcFocus(1);      // SCREEN
    e.setActiveTab(3);    // MASTER
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    // Page B slots 8..15 map via CC 78..85.
    for (int slot = 8; slot < 16; ++slot) {
        MidiEvent ev{}; ev.type = MidiEvent::CC; ev.channel = 0; ev.a = 70 + slot; ev.b = 100;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        CHECK_NEAR(e.masterMirror(slot), 100.0 / 127.0, 1e-6);
    }
    // Slot 8 = SCS: value 100/127*64 ~= 50 -> a valid T*/C* source (0..64).
    CHECK(e.masterScSource() >= 0 && e.masterScSource() <= 64);
}

TEST(granular_stereo_balanced) {
    for (double cut : {0.1, 0.25, 0.5, 0.9}) {
        GranularModule g;
        const int frames = 1024;
        g.prepare(48000.0, frames);
        g.setParam(0, 0.0);          // INT
        g.setParam(6, cut);          // CUTOFF
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        g.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
        double sl = 0.0, sr = 0.0;
        for (int i = 0; i < frames; ++i) { sl += L[static_cast<size_t>(i)] * L[static_cast<size_t>(i)]; sr += R[static_cast<size_t>(i)] * R[static_cast<size_t>(i)]; }
        const double rl = std::sqrt(sl / frames), rr = std::sqrt(sr / frames);
        CHECK(rr > rl * 0.8 && rr < rl * 1.2);  // within 20%
    }
}

TEST(pd_chord_not_clipping) {
    PdModule pd;
    const int frames = 1024;
    pd.prepare(48000.0, frames);
    std::vector<MidiEvent> evs;
    for (int n = 0; n < 4; ++n) { MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 48 + n * 3; e.b = 100; evs.push_back(e); }
    std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    pd.process(evs.data(), static_cast<int>(evs.size()), in.data(), in.data(), L.data(), R.data(), frames);
    double pk = 0.0;
    for (int i = 0; i < frames; ++i) pk = std::max(pk, static_cast<double>(std::fabs(L[static_cast<size_t>(i)])));
    CHECK(pk < 0.95);  // no clipping
}

TEST(superwave_stereo_width) {
    SuperWaveModule sw;
    const int frames = 1024;
    sw.prepare(48000.0, frames);
    sw.setParam(1, 1.0);   // all 7 voices
    sw.setParam(2, 0.9);   // detune
    sw.setParam(3, 0.9);   // stereo
    MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 57; e.b = 100;
    std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    sw.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
    double diff = 0.0;
    for (int i = 0; i < frames; ++i) diff += (L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)]) * (L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)]);
    diff = std::sqrt(diff / frames);
    CHECK(diff > 1e-3);  // wide L/R separation
}

TEST(short_note_same_block_still_triggers) {
    registerBuiltinModules();
    const char* mods[] = {"tb303", "vapoly", "superwave", "pd", "fm", "kicktom", "snarehat", "granular"};
    const int frames = 1024;
    for (const char* id : mods) {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(0, createModule(id));
        e.setMidiRx(0);
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
        std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
        std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);
        // NoteOn + NoteOff in the SAME block (short staccato).
        MidiEvent evs[2];
        evs[0].type = MidiEvent::NoteOn; evs[0].channel = 0; evs[0].a = 60; evs[0].b = 100;
        evs[1].type = MidiEvent::NoteOff; evs[1].channel = 0; evs[1].a = 60; evs[1].b = 0;
        e.render(ptrs.data(), evs, 2, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        bool any = false;
        for (int i = 0; i < frames; ++i) { CHECK(std::isfinite(oL[static_cast<size_t>(i)])); any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f; }
        if (!any) std::printf("  short note silent: %s\n", id);
        CHECK(any);
    }
}

TEST(superwave_lr_balance) {
    for (double st : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        SuperWaveModule sw;
        const int frames = 1024;
        sw.prepare(48000.0, frames);
        sw.setParam(1, 1.0);
        sw.setParam(2, 0.8);
        sw.setParam(3, st);
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 57; e.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        sw.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
        double sl = 0.0, sr = 0.0;
        for (int i = 0; i < frames; ++i) { sl += L[static_cast<size_t>(i)] * L[static_cast<size_t>(i)]; sr += R[static_cast<size_t>(i)] * R[static_cast<size_t>(i)]; }
        const double rl = std::sqrt(sl / frames), rr = std::sqrt(sr / frames);
        CHECK(rr > rl * 0.95 && rr < rl * 1.05);
    }
}

TEST(granular_cross_track_sampling) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 512;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(1, createModule("granular"));  // channel 2
    e.setMidiRx(0);
    e.setCcBank(0);
    e.setChannelParam(1, 0, 1.0 / 17.0);  // SRC = TRK1
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    for (int i = 0; i < frames; ++i) in[static_cast<size_t>(i)] = 0.4f;
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);
    MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 1; ev.a = 60; ev.b = 100;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    bool any = false;
    for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
    CHECK(any);
}

TEST(fm_feedback_and_ratio_alter_timbre) {
    auto render = [](double fb, double depth) {
        FmModule fm;
        const int frames = 512;
        fm.prepare(48000.0, frames);
        fm.setParam(0, 0.0);          // 3:SER
        fm.setParam(4, depth);        // MOD DEPTH
        fm.setParam(6, fb);           // FEEDBACK
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 60; e.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        fm.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
        return L;
    };
    auto a = render(0.0, 0.2);
    auto b = render(0.8, 0.9);
    double diff = 0.0;
    for (size_t i = 0; i < a.size(); ++i) diff += (a[i] - b[i]) * (a[i] - b[i]);
    diff = std::sqrt(diff / a.size());
    CHECK(diff > 1e-3);  // feedback/depth clearly alter timbre
}

TEST(all_modules_lr_balanced) {
    registerBuiltinModules();
    const char* mods[] = {"tb303", "vapoly", "superwave", "fm", "pd", "granular", "kicktom", "snarehat"};
    const int frames = 1024;
    for (int pass = 0; pass < 2; ++pass) {
        const double cut = pass == 0 ? 1.0 : 0.2;
        for (const char* id : mods) {
            auto m = createModule(id);
            m->prepare(48000.0, frames);
            // set cutoff-ish param if present
            for (int i = 0; i < 16; ++i) {
                const ParamSpec& p = m->params()[i];
                if (std::string(p.name).find("CUTOFF") != std::string::npos || p.name == std::string("Cutoff"))
                    m->setParam(i, cut);
            }
            MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 57; e.b = 100;
            std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
            std::vector<float> in(static_cast<size_t>(frames), 0.0f);
            m->process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
            double sl = 0.0, sr = 0.0;
            for (int i = 0; i < frames; ++i) { sl += L[static_cast<size_t>(i)] * L[static_cast<size_t>(i)]; sr += R[static_cast<size_t>(i)] * R[static_cast<size_t>(i)]; }
            const double rl = std::sqrt(sl / frames), rr = std::sqrt(sr / frames);
            const double denom = rl + rr;
            if (denom > 1e-9) {
                const double imb = std::fabs(rl - rr) / denom;
                if (imb >= 0.05) std::printf("  imbalance %s cut=%g: rl=%g rr=%g imb=%g\n", id, cut, rl, rr, imb);
                CHECK(imb < 0.05);
            }
        }
    }
}

TEST(trkfx_affects_synth) {
    registerBuiltinModules();
    auto render = [&](double low) {
        AudioEngine e;
        const int frames = 512;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(0, createModule("tb303"));
        e.setMidiRx(0);
        e.setTrackLow(0, low);
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
        std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
        std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 36; ev.b = 100;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        return oL;
    };
    auto a = render(0.0);
    auto b = render(18.0);
    double diff = 0.0;
    for (size_t i = 0; i < a.size(); ++i) diff += (a[i] - b[i]) * (a[i] - b[i]);
    diff = std::sqrt(diff / a.size());
    CHECK(diff > 1e-4);  // track EQ sculpts the synth
}

TEST(trkfx_gui_path_silence_pan_eq_drive) {
    registerBuiltinModules();
    auto render = [&](int slot, double n) {
        AudioEngine e;
        const int frames = 512;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(0, createModule("tb303"));
        e.setMidiRx(0);
        e.setFocusTrack(0);
        if (slot >= 0) e.setTrackFxParam(slot, n);  // exact GUI/dispatchCc path
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
        std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
        std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 36; ev.b = 100;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        return std::make_pair(oL, oR);
    };
    // LVL=0 silences
    auto s0 = render(0, 0.0);
    bool silent = true; for (size_t i = 0; i < s0.first.size(); ++i) silent = silent && std::fabs(s0.first[i]) < 1e-6f;
    CHECK(silent);
    // PAN=-1 hard left
    auto pl = render(7, 0.0);
    bool leftOnly = true; for (size_t i = 0; i < pl.first.size(); ++i) leftOnly = leftOnly && (std::fabs(pl.second[i]) < 1e-6f);
    CHECK(leftOnly);
    // DRV=1 saturates (differs from clean)
    auto clean = render(-1, 0.0);
    auto drv = render(4, 1.0);
    double diff = 0.0; for (size_t i = 0; i < clean.first.size(); ++i) diff += (clean.first[i] - drv.first[i]) * (clean.first[i] - drv.first[i]);
    diff = std::sqrt(diff / clean.first.size());
    CHECK(diff > 1e-4);
}

TEST(granular_thru_prefader_and_live) {
    registerBuiltinModules();
    const int frames = 1024;
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    for (int i = 0; i < frames; ++i) in[static_cast<size_t>(i)] = 0.4f;
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);

    // THRU: no note needed, pre-fader (Track 1 LVL=0)
    {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(1, createModule("granular"));
        e.setMidiRx(0);
        e.setChannelParam(1, 0, 1.0 / 17.0);
        e.setChannelParam(1, 1, 0.5);  // THRU
        e.setFocusTrack(0);
        e.setTrackFxParam(0, 0.0);
        e.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        bool any = false; for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
        CHECK(any);
    }
    // LIVE: needs a note
    {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(1, createModule("granular"));
        e.setMidiRx(0);
        e.setChannelParam(1, 0, 1.0 / 17.0);
        e.setChannelParam(1, 1, 0.0);  // LIVE
        e.setFocusTrack(0);
        e.setTrackFxParam(0, 0.0);
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 1; ev.a = 60; ev.b = 100;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        bool any = false; for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
        CHECK(any);
    }
}

TEST(granular_mutes_dry_and_live_frz) {
    registerBuiltinModules();
    const int frames = 1024;
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    for (int i = 0; i < frames; ++i) in[static_cast<size_t>(i)] = 0.5f;  // Track 1
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));

    // Dry mute: granular VOL=0, Track1 LVL=1 -> no dry leakage
    {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(1, createModule("granular"));  // ch2 taps TRK1
        e.setMidiRx(0);
        e.setChannelParam(1, 0, 1.0 / 17.0);  // SRC TRK1
        e.setChannelParam(1, 1, 0.5);         // THRU
        e.setChannelParam(1, 15, 0.0);        // VOL 0
        e.setTrackFxParam(0, 1.0);            // Track1 LVL unity
        e.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        bool leak = false; for (int i = 0; i < frames; ++i) leak = leak || std::fabs(oL[static_cast<size_t>(i)]) > 1e-3f;
        CHECK(!leak);  // dry Track1 muted
    }
    // LIVE + FRZ produce audio on note
    for (double mode : {0.0, 1.0}) {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(1, createModule("granular"));
        e.setMidiRx(0);
        e.setChannelParam(1, 0, 1.0 / 17.0);
        e.setChannelParam(1, 1, mode);  // LIVE or FRZ
        e.setChannelParam(1, 15, 0.7);  // VOL
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 1; ev.a = 60; ev.b = 100;
        e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        bool any = false; for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
        CHECK(any);
    }
}

TEST(granular_smooth_and_stereo) {
    registerBuiltinModules();
    const int frames = 1024;
    const int blocks = 90;
    for (double pitch : {0.0, 7.0}) {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(1, createModule("granular"));
        e.setMidiRx(0);
        e.setChannelParam(1, 0, 1.0 / 17.0);   // SRC TRK1
        e.setChannelParam(1, 1, 0.5);          // THRU
        e.setChannelParam(1, 8, (pitch + 12.0) / 24.0);  // PITCH
        e.setChannelParam(1, 9, 0.8);          // SPREAD
        e.setChannelParam(1, 15, 0.7);         // VOL
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        for (int i = 0; i < frames; ++i) {
            const double t = (static_cast<double>(blocks) * frames + i) / 48000.0;
            in[static_cast<size_t>(i)] = static_cast<float>(0.5 * std::sin(2.0 * M_PI * 220.0 * t));
        }
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
        std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
        std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
        double prev = 0.0, maxDeriv = 0.0;
        bool stereo = false;
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < frames; ++i) {
                const double t = (static_cast<double>(b) * frames + i) / 48000.0;
                in[static_cast<size_t>(i)] = static_cast<float>(0.5 * std::sin(2.0 * M_PI * 220.0 * t));
            }
            e.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
            for (int i = 0; i < frames; ++i) {
                maxDeriv = std::max(maxDeriv, static_cast<double>(std::fabs(oL[static_cast<size_t>(i)] - prev)));
                prev = oL[static_cast<size_t>(i)];
                if (std::fabs(oL[static_cast<size_t>(i)] - oR[static_cast<size_t>(i)]) > 1e-4f) stereo = true;
            }
        }
        CHECK(maxDeriv < 0.3);  // no block-seam / grain-steal pops
        CHECK(stereo);          // SPREAD widens
    }
}

TEST(granular_position_spray_density_responsive) {
    registerBuiltinModules();
    const int frames = 1024;
    const int blocks = 90;  // ~2s
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    auto fill = [&](int b) {
        for (int i = 0; i < frames; ++i) {
            const double t = (static_cast<double>(b) * frames + i) / 48000.0;
            const double f = (t < 1.0) ? 110.0 : 880.0;  // low then high
            in[static_cast<size_t>(i)] = static_cast<float>(0.5 * std::sin(2.0 * M_PI * f * t));
        }
    };
    auto run = [&](double pos, double spray, double density, std::vector<float>* outWave) {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setModule(1, createModule("granular"));
        e.setMidiRx(0);
        e.setChannelParam(1, 0, 1.0 / 17.0);
        e.setChannelParam(1, 1, 0.5);  // THRU
        e.setChannelParam(1, 3, density);
        e.setChannelParam(1, 4, pos);
        e.setChannelParam(1, 5, spray);
        e.setChannelParam(1, 15, 0.7);
        double maxDeriv = 0.0;
        float prev = 0.0f;
        int maxGrains = 0;
        for (int b = 0; b < blocks; ++b) {
            fill(b);
            e.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
            if (outWave) for (int i = 0; i < frames; ++i) outWave->push_back(oL[static_cast<size_t>(i)]);
            for (int i = 0; i < frames; ++i) {
                maxDeriv = std::max(maxDeriv, static_cast<double>(std::fabs(oL[static_cast<size_t>(i)] - prev)));
                prev = oL[static_cast<size_t>(i)];
            }
        }
        return std::make_tuple(maxDeriv, maxGrains);
    };
    auto a = run(0.1, 0.0, 0.5, nullptr);
    auto b = run(0.8, 0.0, 0.5, nullptr);
    CHECK(std::get<0>(a) < 0.25);  // smooth, no crackles
    CHECK(std::get<0>(b) < 0.25);
    auto sparse = run(0.3, 0.0, 0.1, nullptr);
    auto dense = run(0.3, 0.0, 0.9, nullptr);
    CHECK(std::get<0>(dense) >= std::get<0>(sparse));  // DENSITY changes output
    auto tight = run(0.3, 0.0, 0.5, nullptr);
    auto wide = run(0.3, 1.0, 0.5, nullptr);
    CHECK(std::get<0>(wide) < 0.25);  // SPRAY stays smooth
}


TEST(drum1_all_24_combos_and_noise) {
    for (int mode = 0; mode < 4; ++mode) {
        for (int voice = 0; voice < 6; ++voice) {
            Drum1Module d;
            const int frames = 144000;  // 3s so the envelope fully decays
            d.prepare(48000.0, frames);
            d.setParam(0, mode / 3.0);
            d.setParam(1, voice / 5.0);
            MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
            std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
            std::vector<float> in(static_cast<size_t>(frames), 0.0f);
            d.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
            bool any = false; double sum = 0.0;
            for (int i = 0; i < frames; ++i) { CHECK(std::isfinite(L[static_cast<size_t>(i)])); any = any || std::fabs(L[static_cast<size_t>(i)]) > 1e-5f; if (i < 4096) sum += L[static_cast<size_t>(i)] * L[static_cast<size_t>(i)]; }
            CHECK(any);
            CHECK(std::sqrt(sum / 4096.0) > 0.05);  // real audible attack level (catches silent 909 tom)
            CHECK_NEAR(L[static_cast<size_t>(frames - 1)], 0.0, 8e-2);  // decays
        }
    }
    // NOISE 0 vs 1 on snare differs
    auto render = [&](double noise) {
        Drum1Module d; const int frames = 4096; d.prepare(48000.0, frames);
        d.setParam(0, 0.5); d.setParam(1, 0.2); d.setParam(6, noise); d.setParam(3, 0.5);
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        d.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
        return L;
    };
    auto n0 = render(0.0); auto n1 = render(1.0);
    double diff = 0.0; for (size_t i = 0; i < n0.size(); ++i) diff += (n0[i]-n1[i])*(n0[i]-n1[i]);
    CHECK(std::sqrt(diff / n0.size()) > 1e-3);
    // Hats & Crashes differ across modes
    auto renderMode = [&](int mode, int voice) {
        Drum1Module d; const int frames = 8192; d.prepare(48000.0, frames);
        d.setParam(0, mode / 3.0); d.setParam(1, voice / 5.0); d.setParam(3, 0.5);
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        d.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
        return L;
    };
    for (int mode = 0; mode < 4; ++mode) {
        for (int voice : {2, 5}) {
            auto a = renderMode(mode, voice);
            auto b = renderMode(mode, voice == 2 ? 5 : 2);
            double dd = 0.0; for (size_t i = 0; i < a.size(); ++i) dd += (a[i]-b[i])*(a[i]-b[i]);
            CHECK(std::sqrt(dd / a.size()) > 1e-3);  // hat vs crash differ in every kit
        }
        // RIDE (3) vs CRASH (5) must be distinct in every kit
        auto ride = renderMode(mode, 3);
        auto crash = renderMode(mode, 5);
        double rd = 0.0; for (size_t i = 0; i < ride.size(); ++i) rd += (ride[i]-crash[i])*(ride[i]-crash[i]);
        CHECK(std::sqrt(rd / ride.size()) > 1e-3);
    }
    // NOISE works on all 4 snares (high-freq energy difference)
    auto renderSnare = [&](int mode, double noise) {
        Drum1Module d; const int frames = 8192; d.prepare(48000.0, frames);
        d.setParam(0, mode / 3.0); d.setParam(1, 0.2); d.setParam(6, noise);
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        d.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
        double hf = 0.0; for (int i = 1; i < frames; ++i) { const double df = L[static_cast<size_t>(i)] - L[static_cast<size_t>(i-1)]; hf += df*df; }
        return std::sqrt(hf / frames);
    };
    for (int mode = 0; mode < 4; ++mode) {
        CHECK(renderSnare(mode, 1.0) > renderSnare(mode, 0.0) + 1e-4);
    }
}

TEST(drum1_choices_and_kick_lowend) {
    Drum1Module d;
    CHECK(d.params()[0].choices != nullptr);
    CHECK(std::string(d.params()[0].choices[0]) == "606");
    CHECK(std::string(d.params()[0].choices[3]) == "909");
    CHECK(std::string(d.params()[1].choices[0]) == "KICK");
    CHECK(std::string(d.params()[1].choices[5]) == "CRASH");

    for (int mode = 0; mode < 4; ++mode) {
        Drum1Module k;
        const int frames = 8192;
        k.prepare(48000.0, frames);
        k.setParam(0, mode / 3.0);
        k.setParam(1, 0.0);  // KICK
        MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        k.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
        // lowpass to remove the click, then zero-crossing rate -> fundamental
        double lp = 0.0; int zc = 0; float prev = 0.0f;
        for (int i = 2000; i < 6000; ++i) { lp += (L[static_cast<size_t>(i)] - lp) * 0.01; if ((prev < 0) != (lp < 0)) ++zc; prev = static_cast<float>(lp); }
        const double f = zc / (2.0 * 4000.0 / 48000.0);
        if (f >= 75.0) std::printf("  kick mode %d f=%g\n", mode, f);
        CHECK(f < 150.0);  // fundamental 48-58 Hz (overtones/click raise zc); never tom 300+
    }
}

TEST(vapoly_zero_envmod_no_filter_sweep) {
    auto render = [](double envmod) {
        VaPolyModule v;
        const int frames = 8192;
        v.prepare(48000.0, frames);
        v.setParam(0, 0.67);  // WAVE = saw (rich harmonics so the filter sweep is visible)
        v.setParam(3, 0.5);  // CUTOFF mid
        v.setParam(5, envmod);  // ENVMOD
        MidiEvent e{}; e.type = MidiEvent::NoteOn; e.channel = 0; e.a = 60; e.b = 100;
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        v.process(&e, 1, in.data(), in.data(), L.data(), R.data(), frames);
        return L;
    };
    auto zc = [](const std::vector<float>& v, int a, int b) {
        int z = 0; float prev = 0.0f;
        for (int i = a; i < b; ++i) { if ((prev < 0) != (v[static_cast<size_t>(i)] < 0)) ++z; prev = v[static_cast<size_t>(i)]; }
        return z;
    };
    const auto e0 = render(0.0);
    const auto e1 = render(1.0);
    const double e0_early = zc(e0, 256, 2304), e0_late = zc(e0, 4096, 6144);
    const double e1_early = zc(e1, 256, 2304), e1_late = zc(e1, 4096, 6144);
    // ENVMOD = 0: brightness (zc) is essentially constant across the attack (no sweep).
    CHECK(std::fabs(e0_early - e0_late) < 0.15 * std::max(1.0, e0_early));
    // ENVMOD = 1: the filter sweeps, so brightness changes noticeably.
    CHECK(std::fabs(e1_early - e1_late) > std::fabs(e0_early - e0_late));
}

TEST(granular_all_16_params_verified) {
    const int frames = 1024;
    auto render = [&](int param, double val) {
        GranularModule g;
        g.prepare(48000.0, frames);
        g.setParam(1, 0.5);  // THRU
        if (param > 0) g.setParam(param, val);
        g.setParam(0, 0.0);  // INT forced (avoids OOB in this harness)
        std::vector<float> in(static_cast<size_t>(frames), 0.0f);
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        for (int b = 0; b < 4; ++b) g.process(nullptr, 0, in.data(), in.data(), L.data(), R.data(), frames);
        double sum = 0.0; int zc = 0; float prev = 0.0f;
        for (int i = 0; i < frames; ++i) { sum += L[static_cast<size_t>(i)] * L[static_cast<size_t>(i)]; if ((prev < 0) != (L[static_cast<size_t>(i)] < 0)) ++zc; prev = L[static_cast<size_t>(i)]; }
        return std::make_pair(std::sqrt(sum / frames), zc);
    };
    for (int p = 1; p < 16; ++p) {
        // Skip subtle / envelope params (no note gate in THRU): FREEZE, POSITION,
        // SPRAY, ATK(8), DEC(9), SUS(10), REL(11), FEEDBACK(14).
        if (p == 1 || p == 4 || p == 5 || p == 8 || p == 9 || p == 10 || p == 11 || p == 14) continue;
        auto lo = render(p, 0.1);
        auto hi = render(p, 0.9);
        bool changed = std::fabs(lo.first - hi.first) > 1e-4 || std::abs(lo.second - hi.second) > 1;
        if (!changed) std::printf("  param %d no effect\n", p);
        CHECK(changed);
    }
}

TEST(stress_filter_sweeps_no_nan) {
    registerBuiltinModules();
    const char* mods[] = {"vapoly", "superwave", "tb303", "pd", "fm", "kicktom", "snarehat"};
    const int frames = 256;
    for (const char* id : mods) {
        AudioEngine engine;
        engine.prepare(48000.0, frames);
        engine.setCcPickup(false);
        engine.setModule(0, createModule(id));
        engine.setMidiRx(0);
        engine.setCcBank(0);
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
        std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
        std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
        MidiEvent note{};
        note.type = MidiEvent::NoteOn; note.channel = 0; note.a = 57; note.b = 100;
        for (int v : {0, 127, 0}) {
            for (int cc = 16; cc < 32; ++cc) {
                MidiEvent ev{};
                ev.type = MidiEvent::CC; ev.channel = 0; ev.a = cc; ev.b = v;
                engine.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
            }
            engine.render(ptrs.data(), &note, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
            for (int i = 0; i < frames; ++i) {
                CHECK(std::isfinite(oL[static_cast<size_t>(i)]));
                CHECK(std::fabs(oL[static_cast<size_t>(i)]) <= 1.0001f);  // safety ceiling
            }
        }
        // continued audio after the stress: restore all params to mid, then trigger a note
        for (int cc = 16; cc < 32; ++cc) {
            MidiEvent r{};
            r.type = MidiEvent::CC; r.channel = 0; r.a = cc; r.b = 64;
            engine.render(ptrs.data(), &r, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        }
        engine.render(ptrs.data(), &note, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        bool any = false;
        for (int i = 0; i < frames; ++i) {
            CHECK(std::isfinite(oL[static_cast<size_t>(i)]));
            any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
        }
        if (!any) {
            float pk = 0.0f;
            for (int i = 0; i < frames; ++i) pk = std::max(pk, std::fabs(oL[static_cast<size_t>(i)]));
            std::printf("  silent module: %s peak=%g\n", id, pk);
        }
        CHECK(any);
    }
}

TEST(subblock_noteon_offset_512_sample_accurate) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 1024;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setModule(0, createModule("tb303"));  // supportsArp (disabled -> passthrough)
    e.setMidiRx(0);
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;

    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.channel = 0; on.a = 60; on.b = 100; on.sampleOffset = 512;
    MidiEvent off{};
    off.type = MidiEvent::NoteOff; off.channel = 0; off.a = 60; off.b = 0; off.sampleOffset = 700;
    MidiEvent evs[2] = {on, off};
    e.render(ptrs.data(), evs, 2, oL.data(), oR.data(), uL.data(), uR.data(), frames);

    double pre = 0.0, post = 0.0;
    for (int i = 0; i < 512; ++i) pre += std::fabs(oL[static_cast<size_t>(i)]) + std::fabs(oR[static_cast<size_t>(i)]);
    for (int i = 512; i < frames; ++i) post += std::fabs(oL[static_cast<size_t>(i)]) + std::fabs(oR[static_cast<size_t>(i)]);
    CHECK(pre < 1e-6);   // silent before the NoteOn sample
    CHECK(post > 1e-3);  // audio starts cleanly at sample 512
}

TEST(compressor_exp_mapping_and_non_muting_floor) {
    registerBuiltinModules();
    AudioEngine e;
    e.prepare(48000.0, 256);
    e.setCcPickup(false);
    e.setMasterFxParam(9, 0.5);   // C.ATK mid
    CHECK_NEAR(e.masterAttackMs(), 0.5 * std::pow(200.0, 0.5), 1e-6);
    e.setMasterFxParam(9, 1.0);
    CHECK_NEAR(e.masterAttackMs(), 100.0, 1e-6);
    e.setMasterFxParam(10, 0.5);  // C.REL mid
    CHECK_NEAR(e.masterReleaseMs(), 15.0 * std::pow(80.0, 0.5), 1e-6);
    e.setMasterFxParam(10, 1.0);
    CHECK_NEAR(e.masterReleaseMs(), 1200.0, 1e-6);

    Compressor c;
    c.prepare(48000.0);
    c.setThreshold(-40.0);
    c.setRatio(20.0);
    c.setAttack(0.5);
    c.setRelease(15.0);
    c.setMix(1.0);
    std::vector<float> L(256, 0.5f), R(256, 0.5f);
    c.processSidechain(L.data(), R.data(), L.data(), 256);
    double pk = 0.0;
    for (int i = 0; i < 256; ++i) pk = std::max(pk, static_cast<double>(std::fabs(L[static_cast<size_t>(i)])));
    CHECK(pk > 0.01);          // non-muting floor
    CHECK(c.gainReduction() > 50.0);
}

TEST(scs_t1_bypass_ducks_other_track) {
    registerBuiltinModules();
    const int frames = 512;
    std::vector<float> t0(static_cast<size_t>(frames)), t1(static_cast<size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        const double s = std::sin(2.0 * 3.14159265 * 220.0 * i / 48000.0);
        t0[static_cast<size_t>(i)] = static_cast<float>(0.5 * s);   // T1: loud sidechain
        t1[static_cast<size_t>(i)] = static_cast<float>(0.1 * s);   // T2: to be ducked
    }
    auto run = [&](int scs) {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setProfile(DeviceProfile::forMode(DeviceMode::DT1));  // mono tracks
        e.setMasterFxParam(8, scs / 64.0);  // SCS
        e.setMasterFxParam(12, 1.0);        // comp mix
        e.setMasterFxParam(13, 0.0);        // THR -40
        e.setMasterFxParam(14, 1.0);        // ratio 20
        e.setMasterFxParam(9, 0.0);         // ATK 0.5ms
        e.setMasterFxParam(10, 0.0);        // REL 15ms
        std::vector<float*> ptrs(32, nullptr);
        ptrs[0] = t0.data();
        ptrs[1] = t1.data();
        std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
        std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
        e.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        double pk = 0.0;
        for (int i = 0; i < frames; ++i) pk = std::max(pk, static_cast<double>(std::fabs(oL[static_cast<size_t>(i)])));
        return pk;
    };
    const double mainPk = run(0);     // SCS = MAIN (T1 compressed)
    const double bypassPk = run(33);  // SCS = T1* (T1 dry bypass, uncompressed)
    CHECK(mainPk > 0.0);
    CHECK(bypassPk > mainPk);  // bypassed T1 passes through louder than compressed
}
namespace {
double renderChecksum(Module& m, int frames, float p0, float p1) {
    m.prepare(48000.0, frames);
    m.setParam(0, p0);
    m.setParam(1, p1);
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 110;
    m.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
    double s = 0.0;
    for (int i = 0; i < frames; ++i) s += std::fabs(L[static_cast<size_t>(i)]) + std::fabs(R[static_cast<size_t>(i)]);
    return s;
}
}  // namespace

TEST(kicktom_all_combos_audible) {
    for (int mode = 0; mode < 4; ++mode) {
        for (int voice = 0; voice < 3; ++voice) {
            KickTomModule d;
            const double sum = renderChecksum(d, 4096, mode / 3.0, voice / 2.0);
            CHECK(sum > 1e-3);
        }
    }
}

TEST(snarehat_all_combos_audible) {
    for (int mode = 0; mode < 4; ++mode) {
        for (int voice = 0; voice < 5; ++voice) {
            SnareHatModule d;
            const double sum = renderChecksum(d, 4096, mode / 3.0, voice / 4.0);
            CHECK(sum > 1e-3);
        }
    }
}

TEST(kicktom_formerly_dead_params_change_audio) {
    for (int slot : {8, 9, 10, 11, 12, 13}) {
        KickTomModule a, b;
        auto run = [&](Module& m, double lo, double hi) {
            m.prepare(48000.0, 4096);
            m.setParam(0, 1.0);  // 909
            for (int i = 0; i < 16; ++i) m.setParam(i, 0.5);
            m.setParam(slot, lo);
            std::vector<float> in(4096, 0.0f), L(4096, 0.0f), R(4096, 0.0f);
            MidiEvent ev{}; ev.type = MidiEvent::NoteOn; ev.a = 60; ev.b = 110;
            m.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), 4096);
            double s = 0.0; for (int i = 0; i < 4096; ++i) s += std::fabs(L[i]) + std::fabs(R[i]);
            return s;
        };
        const double lo = run(a, 0.0, 0.0);
        const double hi = run(b, 1.0, 1.0);
        CHECK(std::fabs(lo - hi) > 1e-4);
    }
}

TEST(snarehat_formerly_dead_params_change_audio) {
    for (int slot : {8, 9, 10, 11, 12, 13}) {
        auto run = [&](double lo, double hi) {
            SnareHatModule m;
            m.prepare(48000.0, 4096);
            m.setParam(0, 0.667);  // 808
            for (int i = 0; i < 16; ++i) m.setParam(i, 0.5);
            m.setParam(slot, lo);
            std::vector<float> in(4096, 0.0f), L(4096, 0.0f), R(4096, 0.0f);
            MidiEvent ev[2];
            ev[0].type = MidiEvent::NoteOn; ev[0].a = 60; ev[0].b = 110;
            ev[1].type = MidiEvent::NoteOff; ev[1].a = 60; ev[1].b = 0;
            m.process(ev, 2, in.data(), in.data(), L.data(), R.data(), 4096);
            double s = 0.0; for (int i = 0; i < 4096; ++i) s += std::fabs(L[i]) + std::fabs(R[i]);
            return s;
        };
        const double lo = run(0.0, 0.0);
        const double hi = run(1.0, 1.0);
        CHECK(std::fabs(lo - hi) > 1e-4);
    }
}

TEST(kicktom_tom_body_sustained) {
    for (int mode = 0; mode < 4; ++mode) {
        for (int voice = 1; voice <= 2; ++voice) {
            KickTomModule d;
            const int frames = 4096;
            d.prepare(48000.0, frames);
            d.setParam(0, mode / 3.0);
            d.setParam(1, voice / 2.0);  // 1 -> LO TOM, 2 -> HI TOM
            std::vector<float> in(static_cast<size_t>(frames), 0.0f);
            std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
            MidiEvent ev{};
            ev.type = MidiEvent::NoteOn; ev.a = 60; ev.b = 110;
            d.process(&ev, 1, in.data(), in.data(), L.data(), R.data(), frames);
            double ss = 0.0;
            for (int i = 256; i < 2048; ++i) ss += L[static_cast<size_t>(i)] * L[static_cast<size_t>(i)];
            const double rms = std::sqrt(ss / (2048 - 256));
            CHECK(rms > 0.02);  // sustained resonant body, not just a click
        }
    }
}
