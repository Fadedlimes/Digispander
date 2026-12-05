#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "AudioEngine.h"
#include "MidiClock.h"
#include "MidiInputRouter.h"
#include "MidiRingBuffer.h"
#include "ModuleRegistry.h"
#include "PresetStore.h"
#include "RegisterModules.h"
#include "SessionJson.h"
#include "PdCurveShape.h"

using namespace expander;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

int main() {
    registerBuiltinModules();
    MidiRingBuffer ring(4096);
    MidiInputRouter router;
    router.bindRing(ring);

    // Feed a JUCE noteOn and controllerEvent through the real callback path.
    juce::MidiMessage noteOn = juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100);
    juce::MidiMessage cc = juce::MidiMessage::controllerEvent(1, 70, 100);
    router.dispatch(noteOn);
    router.dispatch(cc);

    AudioEngine engine;
    const int frames = 256;
    engine.prepare(48000.0, frames);
    engine.setModule(0, createModule("tb303"));
    engine.setMidiRx(0);
    engine.setCcBank(1);  // 70-85

    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;

    MidiEvent evs[16];
    const int n = ring.pop(evs, 16);
    CHECK(n == 2);

    std::vector<float> oL(static_cast<size_t>(frames), 0.0f), oR(static_cast<size_t>(frames), 0.0f);
    std::vector<float> uL(static_cast<size_t>(frames), 0.0f), uR(static_cast<size_t>(frames), 0.0f);
    engine.render(ptrs.data(), evs, n, oL.data(), oR.data(), uL.data(), uR.data(), frames);

    CHECK(engine.noteOnCount() >= 1);
    CHECK(engine.ccCount() >= 1);
    // CC 70 -> slot 0 -> param 0 = 100/127
    CHECK(engine.paramMirror(0, 0) > 0.7f);
    bool any = false;
    for (int i = 0; i < frames; ++i) any = any || std::fabs(oL[static_cast<size_t>(i)]) > 1e-5f;
    CHECK(any);

    // ---- End-to-end: Digitakt 24-PPQN clock at 130 BPM drives the ARP ----
    // (MidiInputRouter -> MidiRingBuffer -> AudioEngine::process, NOT Channel alone).
    {
        MidiRingBuffer aring(4096);
        MidiInputRouter arouter;
        arouter.bindRing(aring);
        g_midiClock.active.store(0);
        g_midiClock.bpm.store(0.0);

        AudioEngine ae;
        const int block = 512;
        ae.prepare(48000.0, block);
        ae.setModule(0, createModule("tb303"));
        ae.setMidiRx(0);
        ae.setChannelArpParam(0, 0, 1.0);        // ARP ON
        ae.setChannelArpParam(0, 2, 3.0 / 8.0);  // RATE 1/8
        ae.setChannelArpParam(0, 3, 0.34);       // OCT 2
        ae.setChannelArpParam(0, 4, 0.0);        // GATE short
        ae.setChannelArpParam(0, 7, 0.4);        // internal BPM 120
        ae.setChannelParam(0, 9, 0.0);           // plucky tb303
        ae.setChannelParam(0, 10, 0.0);

        // 24 PPQN at 130 BPM -> one tick every dt seconds. Drive with exact stepped
        // timestamps (no sleeps) so the test is fully deterministic on any runner.
        const double dt = 60.0 / (130.0 * 24.0);
        // Base 10s in the future so lastTickMs stays "fresh" for the whole render
        // (the arp's isActive timeout is 1s), independent of how fast/slow CI runs.
        const double base = std::chrono::duration<double>(
            std::chrono::steady_clock::now().time_since_epoch()).count() + 10.0;
        for (int i = 0; i < 8; ++i)
            arouter.dispatchAt(juce::MidiMessage::midiClock(), base + i * dt);
        arouter.dispatch(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100));
        CHECK(std::fabs(g_midiClock.bpm.load() - 130.0) < 10.0);

        std::vector<float> ain(static_cast<size_t>(block) * 32, 0.0f);
        std::vector<float*> aptrs(32);
        for (int i = 0; i < 32; ++i) aptrs[static_cast<size_t>(i)] = ain.data() + static_cast<size_t>(i) * block;
        std::vector<float> aL(static_cast<size_t>(block)), aR(static_cast<size_t>(block));
        std::vector<float> aUL(static_cast<size_t>(block)), aUR(static_cast<size_t>(block));

        std::vector<float> mono;
        for (int b = 0; b < 96; ++b) {  // ~1 s
            MidiEvent evs2[256];
            const int nn = aring.pop(evs2, 256);
            ae.render(aptrs.data(), evs2, nn, aL.data(), aR.data(), aUL.data(), aUR.data(), block);
            for (int i = 0; i < block; ++i) mono.push_back(aL[static_cast<size_t>(i)]);
        }
        double env = 0.0, total = 0.0;
        int bursts = 0;
        bool above = false;
        for (float s : mono) {
            const double a = std::fabs(s);
            env = std::max(a, env * 0.9995);
            total += a;
            if (env > 0.04 && !above) { ++bursts; above = true; }
            else if (env < 0.015) above = false;
        }
        CHECK(total > 0.1);    // not silent (the old bug: arp bypassed)
        CHECK(bursts >= 3);    // ~130 BPM 1/8 -> several bursts, not 40 BPM
        CHECK(bursts <= 8);
        g_midiClock.active.store(0);
    }

    // ---- PresetStore round-trip (save / list / load / delete) ----
    {
        const std::string name = "TEST-PATCH";
        PresetData p;
        p.moduleId = "tb303";
        p.name = name;
        p.params.fill(0.5);
        p.params[0] = 0.25;
        p.hasArp = false;
        CHECK(PresetStore::save(p));
        auto lst = PresetStore::list("tb303");
        CHECK(std::find(lst.begin(), lst.end(), name) != lst.end());
        PresetData q;
        CHECK(PresetStore::load("tb303", name, q));
        CHECK(std::fabs(q.params[0] - 0.25) < 1e-9);
        CHECK(std::fabs(q.params[1] - 0.5) < 1e-9);
        CHECK(PresetStore::remove("tb303", name));
        PresetData r;
        CHECK(!PresetStore::load("tb303", name, r));
    }
    // Factory seeding gives new users something to browse.
    {
        PresetStore::seedFactory("vapoly");
        auto lst = PresetStore::list("vapoly");
        CHECK(lst.size() >= 3);
    }

    // ---- Device selection persistence + MIDI router ALL/AUTO logic ----
    {
        Session s;
        s.audioDevice = "My Audio Interface";
        s.midiDevice = "ALL";
        const juce::var v = SessionJson::toVar(s);
        Session t = SessionJson::fromVar(v);
        CHECK(t.audioDevice == "My Audio Interface");
        CHECK(t.midiDevice == "ALL");
    }
    {
        MidiRingBuffer ring;
        MidiInputRouter r;
        r.selectDevice("ALL");  // no real device needed; selection is stored
        r.start(ring, "ALL");   // opens all available (none on CI) -> deterministic name
        CHECK(r.selectedDeviceName() == "ALL MIDI INPUTS");
        r.stop();
    }

    // ---- Custom CC map round-trip ----
    {
        Session s;
        s.reset();
        s.customCcMap[0][0] = 42;
        s.customCcMap[1][3] = 99;
        const juce::var v = SessionJson::toVar(s);
        Session t = SessionJson::fromVar(v);
        CHECK(t.customCcMap[0][0] == 42);
        CHECK(t.customCcMap[1][3] == 99);
        CHECK(t.customCcMap[0][1] == -1);
    }
    // ---- Device profile round-trip ----
    {
        Session s;
        s.reset();
        s.profile = DeviceProfile::forMode(DeviceMode::ST);
        const juce::var v = SessionJson::toVar(s);
        Session t = SessionJson::fromVar(v);
        CHECK(t.profile.mode == DeviceMode::ST);
        CHECK(t.profile.activeChannels == 12);
    }

    // ---- PD CURVE: all 6 curves produce distinct waveforms ----
    {
        double b[6][64];
        for (int t = 0; t < 6; ++t)
            for (int i = 0; i < 64; ++i)
                b[t][i] = pdCurveSample(t, static_cast<double>(i) / 64.0 * 2.0, 0.5);
        for (int a = 0; a < 6; ++a)
            for (int c = a + 1; c < 6; ++c) {
                bool diff = false;
                for (int i = 0; i < 64; ++i)
                    if (std::fabs(b[a][i] - b[c][i]) > 1e-3) diff = true;
                CHECK(diff);  // no two curves identical
            }
    }

    if (failures == 0) { std::printf("JUCE->Engine test PASSED\n"); return 0; }
    std::printf("%d failure(s)\n", failures);
    return 1;
}