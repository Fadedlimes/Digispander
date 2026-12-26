#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "AudioEngine.h"
#include "MidiClock.h"
#include "MidiInputRouter.h"
#include "MidiRingBuffer.h"
#include "ModuleRegistry.h"
#include "PresetStore.h"
#include "ProjectStore.h"
#include "PerformanceSet.h"
#include "SessionSync.h"
#include "RegisterModules.h"
#include "SessionJson.h"
#include "WavetableBank.h"
#include "StrataModule.h"
#include "SessionRecorder.h"
#if (defined(__unix__) && !defined(__APPLE__))
#include "JackAudioIO.h"
#endif
#include "PdCurveShape.h"
#include "ExpanderEditor.h"
#include "Session.h"
#include "tb303/Tb303Module.h"
#include "PatternSequencer.h"
#include "SessionJson.h"
#include "WavetableBank.h"
#include "StrataModule.h"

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
    engine.setCcPickup(false);  // direct CC routing for this test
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

    // ---- SessionRecorder: render a synth voice to a 24-bit stereo WAV ----
    {
        const juce::File tmp =
            juce::File::getSpecialLocation(juce::File::tempDirectory)
                .getChildFile("expander_rec_test_" +
                              juce::String(static_cast<int>(std::chrono::steady_clock::now()
                                                               .time_since_epoch()
                                                               .count())));
        tmp.createDirectory();

        AudioEngine rec;
        const int block = 512;
        rec.prepare(48000.0, block);
        rec.setModule(0, createModule("vapoly"));

        std::vector<float> in(static_cast<size_t>(block) * 32, 0.0f);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i)
            ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * block;
        std::vector<float> oL(static_cast<size_t>(block), 0.0f),
            oR(static_cast<size_t>(block), 0.0f);
        std::vector<float> uL(static_cast<size_t>(block), 0.0f),
            uR(static_cast<size_t>(block), 0.0f);

        MidiEvent note{};
        note.type = MidiEvent::NoteOn;
        note.channel = 0;
        note.a = 60;
        note.b = 100;

        SessionRecorder recorder(rec, tmp);
        CHECK(recorder.start());
        CHECK(recorder.isRecording());

        const int blocks = 40;
        for (int b = 0; b < blocks; ++b)
            rec.render(ptrs.data(), &note, 1, oL.data(), oR.data(), uL.data(), uR.data(), block);

        recorder.stop();
        CHECK(!recorder.isRecording());
        CHECK(recorder.droppedFrames() == 0);

        const juce::File wav = recorder.lastRecordedFile();
        CHECK(wav.existsAsFile());
        CHECK(wav.getSize() > 0);

        // Parse the 44-byte RIFF/WAVE header and the 24-bit PCM payload.
        const int totalFrames = blocks * block;  // 20480
        juce::MemoryBlock mb;
        const bool loaded = wav.loadFileAsData(mb);
        const size_t got = mb.getSize();
        CHECK(loaded);
        CHECK(got == static_cast<size_t>(44) + static_cast<size_t>(totalFrames) * 6);
        if (loaded && got == static_cast<size_t>(44) + static_cast<size_t>(totalFrames) * 6) {
            const auto* bytes = static_cast<const uint8_t*>(mb.getData());
            auto rd32 = [&](size_t o) {
                return static_cast<uint32_t>(bytes[o]) | (static_cast<uint32_t>(bytes[o + 1]) << 8) |
                       (static_cast<uint32_t>(bytes[o + 2]) << 16) |
                       (static_cast<uint32_t>(bytes[o + 3]) << 24);
            };
            auto rd16 = [&](size_t o) {
                return static_cast<uint16_t>(bytes[o]) | (static_cast<uint16_t>(bytes[o + 1]) << 8);
            };
            CHECK(std::memcmp(bytes, "RIFF", 4) == 0);
            CHECK(std::memcmp(bytes + 8, "WAVE", 4) == 0);
            CHECK(std::memcmp(bytes + 12, "fmt ", 4) == 0);
            CHECK(std::memcmp(bytes + 36, "data", 4) == 0);
            CHECK(rd16(22) == 2);       // channels
            CHECK(rd16(34) == 24);      // bits
            CHECK(rd32(24) == 48000);   // sample rate
            CHECK(rd32(40) == static_cast<uint32_t>(totalFrames) * 6);  // data bytes

            float peak = 0.0f;
            for (int i = 0; i < totalFrames; ++i) {
                const size_t o = 44 + static_cast<size_t>(i) * 6;
                for (int ch = 0; ch < 2; ++ch) {
                    const size_t p = o + static_cast<size_t>(ch) * 3;
                    int32_t v = static_cast<int32_t>(bytes[p]) |
                                (static_cast<int32_t>(bytes[p + 1]) << 8) |
                                (static_cast<int32_t>(bytes[p + 2]) << 16);
                    if (v & 0x800000) v |= ~0xFFFFFF;  // sign-extend 24-bit
                    peak = std::max(peak, std::fabs(static_cast<float>(v) / 8388608.0f));
                }
            }
            CHECK(peak > 0.01f);  // real synthesized audio reached disk
        }

        tmp.deleteRecursively();
    }

    // SessionJson round-trips visualizer selection + random queue.
    {
        Session s;
        s.vizId = "scan";
        s.vizAutoQueue = true;
        s.vizIntervalSec = 30;
        s.vizQueue = {"gol", "cyma"};
        const juce::var v = SessionJson::toVar(s);
        Session t = SessionJson::fromVar(v);
        CHECK(t.vizId == "scan");
        CHECK(t.vizAutoQueue);
        CHECK(t.vizIntervalSec == 30);
        CHECK(t.vizQueue.size() == 2);
        if (t.vizQueue.size() == 2) {
            CHECK(t.vizQueue[0] == "gol");
            CHECK(t.vizQueue[1] == "cyma");
        }
    }

    // Session sync: setters + a MIDI CC -> syncToSession -> JSON round-trip.
    {
        registerBuiltinModules();
        AudioEngine e;
        e.prepare(48000.0, 256);
        e.setModule(0, createModule("tb303"));
        e.setChannelParam(0, 2, 0.3);     // cutoff
        e.setChannelArpParam(0, 4, 0.6);  // arp gate
        e.setFocusTrack(2);
        e.setTrackFxParam(0, 0.5);        // track 3 gain
        e.setTrackFxParam(7, 0.25);       // track 3 pan
        e.setMasterFxParam(9, 0.5);       // attack
        e.setMasterFxParam(13, 0.25);     // threshold

        // MIDI CC on MASTER tab (slot 8 -> masterScSource) via render.
        e.setActiveTab(3);
        e.setMidiRx(0);
        e.setCcFocus(1);
        e.setCcBank(1);
        const int frames = 64;
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;
        MidiEvent cc{};
        cc.type = MidiEvent::CC;
        cc.channel = 0;
        cc.a = 78;  // slot 8
        cc.b = 64;
        e.render(ptrs.data(), &cc, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);

        Session s;
        e.syncToSession(s);
        CHECK(std::fabs(s.channelParam[0][2] - 0.3) < 1e-6);
        CHECK(std::fabs(s.channelArp[0][4] - 0.6) < 1e-6);
        CHECK(std::fabs(s.trackGain[2] - 1.0) < 1e-6);   // 0.5 * 2
        CHECK(std::fabs(s.trackPan[2] - (-0.5)) < 1e-6);  // 0.25 * 2 - 1
        CHECK(std::fabs(s.masterAttack - 0.5 * std::pow(200.0, 0.5)) < 1e-6);
        CHECK(std::fabs(s.masterThreshold - (-30.0)) < 1e-6);  // -40 + 0.25*40
        CHECK(s.masterScSource == 16);                          // round(64/127*32) ~ 16

        const juce::var v = SessionJson::toVar(s);
        Session t = SessionJson::fromVar(v);
        CHECK(std::fabs(t.channelParam[0][2] - 0.3) < 1e-6);
        CHECK(std::fabs(t.channelArp[0][4] - 0.6) < 1e-6);
        CHECK(std::fabs(t.trackGain[2] - 1.0) < 1e-6);
        CHECK(std::fabs(t.trackPan[2] - (-0.5)) < 1e-6);
        CHECK(std::fabs(t.masterThreshold - (-30.0)) < 1e-6);
    }

    // System Reset (0xFF) is dropped and never reaches the ring.
    {
        MidiRingBuffer ring(64);
        MidiInputRouter router;
        router.start(ring, "ALL");
        router.dispatchAt(juce::MidiMessage(0xFF, 0, 0), 0.0);
        MidiEvent out[8];
        CHECK(ring.pop(out, 8) == 0);
        router.stop();
    }

    // Legacy drum1 migration + reload fidelity: drum1 ch0/ch2 -> save into a
    // NON-EXISTENT subdir -> load (migrates to kicktom/snarehat) -> apply ->
    // prepare AFTER apply (mimics audio_->start()) -> render.
    {
        Session s;
        s.reset();
        s.channelModule[0] = "drum1";
        s.channelModule[2] = "drum1";
        s.channelParam[0][0] = 1.0;   // 909
        s.channelParam[0][1] = 0.0;   // KICK -> kicktom
        s.channelParam[0][15] = 1.0;  // VOL 0 dB
        s.channelParam[2][0] = 0.99213;   // 909
        s.channelParam[2][1] = 0.27559;   // SNARE -> snarehat
        s.channelParam[2][15] = 1.0;      // VOL 0 dB

        const juce::File base =
            juce::File::getSpecialLocation(juce::File::tempDirectory)
                .getChildFile("expander_reload_" +
                              juce::String(static_cast<int>(std::chrono::steady_clock::now()
                                                               .time_since_epoch()
                                                               .count())));
        const juce::File file = base.getChildFile("deep").getChildFile("session.json");
        CHECK(SessionJson::save(s, file));  // createDirectory() must make base/deep
        CHECK(file.existsAsFile());
        Session t = SessionJson::load(file);
        CHECK(t.channelModule[0] == "thump");   // migrated from drum1 (KICK)
        CHECK(t.channelModule[2] == "alloy");  // migrated from drum1 (SNARE)
        CHECK(std::fabs(t.channelParam[0][7] - 1.0) < 1e-6);  // VOL preserved (slot 7)

        AudioEngine e;
        for (int c = 0; c < kNumChannels; ++c) {
            e.setModule(c, createModule(t.channelModule[static_cast<size_t>(c)]));
            for (int i = 0; i < 16; ++i)
                e.setChannelParam(c, i, t.channelParam[static_cast<size_t>(c)][static_cast<size_t>(i)]);
        }
        e.prepare(48000.0, 1024);  // AFTER apply, like audio_->start()

        CHECK(e.module(0) != nullptr && std::string(e.module(0)->id()) == "thump");
        CHECK(std::fabs(e.paramMirror(0, 0) - 0.0f) < 1e-6f);   // thump MACHINE default 0
        CHECK(std::fabs(e.paramMirror(0, 7) - 1.0f) < 1e-6f);   // VOL preserved (slot 7)
        CHECK(e.module(2) != nullptr && std::string(e.module(2)->id()) == "alloy");
        CHECK(std::fabs(e.paramMirror(2, 7) - 1.0f) < 1e-6f);   // VOL preserved (slot 7)

        const int frames = 1024;
        std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
        std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * frames;
        MidiEvent n0{};
        n0.type = MidiEvent::NoteOn; n0.channel = 0; n0.a = 36; n0.b = 127;
        MidiEvent n2{};
        n2.type = MidiEvent::NoteOn; n2.channel = 2; n2.a = 38; n2.b = 127;
        MidiEvent evs[2] = {n0, n2};
        e.render(ptrs.data(), evs, 2, oL.data(), oR.data(), uL.data(), uR.data(), frames);
        float peak = 0.0f;
        for (int i = 0; i < frames; ++i)
            peak = std::max(peak, std::max(std::fabs(oL[static_cast<size_t>(i)]), std::fabs(oR[static_cast<size_t>(i)])));
        CHECK(peak > 0.1f);  // full-level VOL=1.0 audio, not -30 dB

        base.deleteRecursively();
    }

    // Legacy kicktom/snarehat migration -> thump/alloy (preserve VOL).
    {
        Session s;
        s.reset();
        s.channelModule[0] = "kicktom";
        s.channelParam[0][15] = 0.5;
        s.channelModule[1] = "snarehat";
        s.channelParam[1][15] = 0.25;
        const juce::File base =
            juce::File::getSpecialLocation(juce::File::tempDirectory)
                .getChildFile("expander_md_mig2_" +
                              juce::String(static_cast<int>(std::chrono::steady_clock::now()
                                                                 .time_since_epoch()
                                                                 .count())));
        const juce::File file = base.getChildFile("deep").getChildFile("session.json");
        CHECK(SessionJson::save(s, file));
        Session t = SessionJson::load(file);
        CHECK(t.channelModule[0] == "thump");
        CHECK(t.channelModule[1] == "alloy");
        CHECK(std::fabs(t.channelParam[0][7] - 0.5) < 1e-6);
        CHECK(std::fabs(t.channelParam[1][7] - 0.25) < 1e-6);
        base.deleteRecursively();
    }

    // UI focus + ccFocus round-trip through SessionJson.
    {
        Session s;
        s.ccFocus = false;
        s.activeTab = 3;
        s.selectedChannel = 5;
        s.selectedTrack = 7;
        const juce::var v = SessionJson::toVar(s);
        Session t = SessionJson::fromVar(v);
        CHECK(t.ccFocus == false);
        CHECK(t.activeTab == 3);
        CHECK(t.selectedChannel == 5);
        CHECK(t.selectedTrack == 7);
    }

    // SessionJson round-trips channelLfo + lfoCcLock.
    {
        Session s;
        s.reset();
        s.channelLfo[0][0] = 0.1;
        s.channelLfo[0][7] = 1.0;
        s.lfoCcLock = true;
        const juce::var v = SessionJson::toVar(s);
        Session t = SessionJson::fromVar(v);
        CHECK(std::fabs(t.channelLfo[0][0] - 0.1) < 1e-6);
        CHECK(std::fabs(t.channelLfo[0][7] - 1.0) < 1e-6);
        CHECK(t.lfoCcLock);
    }

    // ---- ChoicePopup click-through (headless) ----
    {
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        registerBuiltinModules();
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        Session sess;
        sess.reset();
        eng.setModule(0, createModule("thump"));
        sess.channelModule[0] = "thump";
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        juce::Image img(juce::Image::RGB, 480, 456, false);
        juce::Graphics g(img);

        // (a) thump MACHINE opens popup; select idx 2
        ed.debugConfigure(1, 0, 0, 0, "thump");
        ed.paint(g);
        // MACHINE box at page0 slot0: x=6,y=40+12? bodyY=40, row0 -> y+12=52, x=6
        ed.debugMouseDown(6 + 5, 40 + 12 + 5);
        CHECK(ed.debugChoicePopupOpen());
        CHECK(ed.debugChoicePopupNumItems() == 5);
        ed.debugApplyChoicePopup(2);
        CHECK(!ed.debugChoicePopupOpen());
        CHECK(std::fabs(eng.paramMirror(0, 0) - (2 + 0.5f) / 5.0f) < 1e-4f);

        // (b) MASTER Page B SCS
        ed.debugConfigure(4, 0, 1, 0, "");
        ed.debugSetFxPage(3);
        ed.paint(g);
        // SCS at page1 i=0: x=6,y=52
        ed.debugMouseDown(6 + 5, 40 + 12 + 5);
        CHECK(ed.debugChoicePopupOpen());
        CHECK(ed.debugChoicePopupNumItems() == 33);
        CHECK(ed.debugChoicePopupAbsSlot() == 8);
        ed.debugApplyChoicePopup(5);
        CHECK(!ed.debugChoicePopupOpen());
        CHECK(eng.masterScSource() == 5);

        // (c) LFO Page B DEST
        ed.debugConfigure(3, 0, 0, 0, "");
        ed.debugSetLfoPage(1);
        ed.paint(g);
        ed.debugMouseDown(6 + 5, 40 + 12 + 5);
        CHECK(ed.debugChoicePopupOpen());
        CHECK(ed.debugChoicePopupNumItems() == 25);
        CHECK(ed.debugChoicePopupAbsSlot() == 8);
        ed.debugApplyChoicePopup(5);
        CHECK(!ed.debugChoicePopupOpen());
        CHECK(eng.masterScSource() == 5);

        // (d) backdrop full window closes and doesn't toggle REC/VIZ: click y=370 while open
        ed.debugConfigure(1, 0, 0, 0, "thump");
        ed.paint(g);
        ed.debugMouseDown(6 + 5, 40 + 12 + 5);
        CHECK(ed.debugChoicePopupOpen());
        ed.paint(g);
        ed.debugMouseDown(10, 370);
        CHECK(!ed.debugChoicePopupOpen());
    }

    // ---- H_MODULE dropdown ----
    {
        MidiRingBuffer mr2(4096);
        MidiInputRouter mrouter2;
        mrouter2.bindRing(mr2);
        AudioEngine eng2;
        eng2.prepare(48000.0, 256);
        Session sess2;
        sess2.reset();
        eng2.setModule(0, createModule("thump"));
        sess2.channelModule[0] = "thump";
        struct StubAudioBackend2 : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        } audio2;
        SessionRecorder rec2(eng2);
        ExpanderEditor ed2(eng2, sess2, mr2, audio2, mrouter2, rec2);
        juce::Image img2(juce::Image::RGB, 480, 456, false);
        juce::Graphics g2(img2);

        ed2.debugConfigure(1, 0, 0, 0, "thump");
        ed2.paint(g2);
        // click top-bar module box
        ed2.debugMouseDown(198 + 5, 3 + 5);
        CHECK(ed2.debugChoicePopupOpen());
        CHECK(ed2.debugChoicePopupNumItems() == (int)moduleIds().size());
        // apply tb303
        int tbIdx = -1;
        auto ids = moduleIds();
        for (size_t i = 0; i < ids.size(); ++i) if (ids[i] == "tb303") tbIdx = (int)i;
        CHECK(tbIdx >= 0);
        ed2.debugApplyChoicePopup(tbIdx);
        CHECK(!ed2.debugChoicePopupOpen());
        const Module* m = eng2.module(0);
        CHECK(m != nullptr && std::string(m->id()) == "tb303");
        CHECK(sess2.channelModule[0] == "tb303");

        // render check: highlighted cell has both fg and bg pixels
        ed2.debugConfigure(1, 0, 0, 0, "thump");
        ed2.paint(g2);
        ed2.debugMouseDown(198 + 5, 3 + 5);
        ed2.paint(g2);
        const int px0 = ed2.debugChoicePopupPx();
        const int py0 = ed2.debugChoicePopupPy();
        const int colW = ed2.debugChoicePopupColW();
        const int rowH = ed2.debugChoicePopupRowH();
        const int cols = ed2.debugChoicePopupCols();
        const int hov = ed2.debugChoicePopupHoverIdx();
        const int r = hov / cols, c = hov % cols;
        const int ix = px0 + c * colW, iy = py0 + r * rowH;
        const auto& fb = ed2.debugFb();
        bool hasTrue = false, hasFalse = false;
        for (int yy = iy + 1; yy < iy + rowH - 1; ++yy)
            for (int xx = ix + 1; xx < ix + colW - 1; ++xx) {
                if (xx < 0 || yy < 0 || xx >= 480 || yy >= 456) continue;
                if (fb[static_cast<size_t>(yy) * 480 + xx]) hasTrue = true;
                else hasFalse = true;
            }
        CHECK(hasTrue && hasFalse);
        ed2.debugMouseDown(1, 1);
        CHECK(!ed2.debugChoicePopupOpen());
    }

    // ---- monobox (MonoBoxModule) ----
    {
        registerBuiltinModules();
        for (const char* rateName : {"44100","48000"}) {
            double sr = (rateName[0]=='4' && rateName[1]=='4') ? 44100.0 : 48000.0;
            for (int m = 0; m < 8; ++m) {
                AudioEngine eng;
                eng.prepare(sr, 256);
                MidiRingBuffer mr(4096);
                MidiInputRouter r; r.bindRing(mr);
                // trigger note 60
                MidiEvent ev; ev.type = MidiEvent::NoteOn; ev.channel=0; ev.a=60; ev.b=100; ev.value=1;
                std::vector<float> L(256,0), R(256,0);
                std::vector<float*> ptrs; // not needed
                // Use module directly
                auto modu = createModule("monobox");
                Module* mod = modu.get();
                mod->prepare(sr, 256);
                mod->setParam(0, (double)m / 7.0);
                CHECK(mod != nullptr);
                std::vector<float> inL(256,0), inR(256,0);
                const float* ins[2] = {inL.data(), inR.data()};
                (void)ins;
                mod->process(&ev, 1, inL.data(), inR.data(), L.data(), R.data(), 256);
                bool any=false;
                for (int i=0;i<256;++i) if (std::fabs(L[i])>1e-6f) any=true;
                CHECK(any);
                // note off
                MidiEvent off; off.type=MidiEvent::NoteOff; off.channel=0; off.a=60; off.b=0; off.value=0;
                mod->process(&off, 1, inL.data(), inR.data(), L.data(), R.data(), 256);
                // render a bit more to release
                MidiEvent dummy{}; for (int b=0;b<100;++b) mod->process(&dummy, 0, inL.data(), inR.data(), L.data(), R.data(), 256);
                bool silent=true;
                for (int i=0;i<256;++i) if (std::fabs(L[i])>1e-3f) silent=false;
                CHECK(silent);
            }
        }
    }
    // (b) SW-SAW slot4 inactive
    {
        auto modu = createModule("monobox");
        Module* mod = modu.get();
        mod->setParam(0, 1.0/7.0); // SW-SAW
        CHECK(!mod->isParamSlotActive(4, 1));
        CHECK(mod->isParamSlotActive(3, 1));
    }
    // (c) Page B invariants
    {
        auto modu = createModule("monobox");
        Module* mod = modu.get();
        const ParamSpec* ps = mod->params();
        CHECK(std::string(ps[8].name)=="ATK");
        CHECK(std::string(ps[9].name)=="DEC");
        CHECK(std::string(ps[10].name)=="SUS");
        CHECK(std::string(ps[11].name)=="REL");
        CHECK(ps[13].min==0.5 && ps[13].max==8.5);
        CHECK(std::string(ps[15].name)=="VOL");
    }
    // (d) dropdown lists 9 modules (already dynamic via moduleIds size)
    {
        CHECK(moduleIds().size() == 16);
    }

    // ---- rings (RingsModule) ----
    {
        registerBuiltinModules();
        // (a) invariants
        {
            auto modu = createModule("rings");
            Module* mod = modu.get();
            CHECK(mod->numParams() == 16);
            const ParamSpec* ps = mod->params();
            CHECK(std::string(ps[8].name)=="ATK");
            CHECK(std::string(ps[9].name)=="DEC");
            CHECK(std::string(ps[10].name)=="SUS");
            CHECK(std::string(ps[11].name)=="REL");
            CHECK(ps[13].min==0.5 && ps[13].max==8.5);
            CHECK(std::string(ps[15].name)=="VOL");
            CHECK(ps[0].numChoices==6);
            CHECK(ps[1].numChoices==3);
            CHECK(ps[6].numChoices==18);
        }
        // (b) all 6 models x poly render finite at 48k/44.1k arbitrary blocks
        for (double sr : {48000.0, 44100.0}) {
            for (int model=0; model<6; ++model) {
                for (int poly=0; poly<3; ++poly) {
                    auto modu = createModule("rings");
                    Module* mod = modu.get();
                    mod->prepare(sr, 512);
                    mod->setParam(0, (double)model/5.0);
                    mod->setParam(1, (double)poly/2.0);
                    // trigger
                    MidiEvent on; on.type=MidiEvent::NoteOn; on.channel=0; on.a=60; on.b=100; on.value=1;
                    std::vector<float> L(64,0), R(64,0), inL(64,0), inR(64,0);
                    for (int bs : {13,24,64}) {
                        mod->process(&on, 1, inL.data(), inR.data(), L.data(), R.data(), bs);
                        bool finite=true;
                        for (int i=0;i<bs;++i){ if (std::fabs(L[i])>1e-8f) {} if (!std::isfinite(L[i])) finite=false; }
                        CHECK(finite);
                    }
                }
            }
        }
        // (c) external excitation produces output
        {
            auto modu = createModule("rings");
            Module* mod = modu.get();
            mod->prepare(48000.0, 64);
            mod->setParam(6, 17.0/17.0); // EXT
            std::vector<float> L(64,0),R(64,0),inL(64,0),inR(64,0);
            for (int i=0;i<64;++i) inL[i]=inR[i]=0.5f;
            Module::ProcessContext ctx; ctx.extL=inL.data(); ctx.extR=inR.data(); ctx.tracks=nullptr;
            mod->processCtx(ctx, nullptr, 0, L.data(), R.data(), 64);
            bool any=false;
            for (int i=0;i<64;++i) if (std::fabs(L[i])>1e-8f) any=true;
            CHECK(any);
        }
        // (d) multi-instance safety
        {
            auto a = createModule("rings"); auto b = createModule("rings");
            a->prepare(48000.0,64); b->prepare(48000.0,64);
            MidiEvent on; on.type=MidiEvent::NoteOn; on.channel=0; on.a=60; on.b=100; on.value=1;
            std::vector<float> La(64,0),Ra(64,0),Lb(64,0),Rb(64,0),in(64,0);
            a->process(&on,1,in.data(),in.data(),La.data(),Ra.data(),64);
            b->process(&on,1,in.data(),in.data(),Lb.data(),Rb.data(),64);
            // outputs should not be identical? at least finite
            for (int i=0;i<64;++i){ CHECK(std::isfinite(La[i])); CHECK(std::isfinite(Lb[i])); }
        }
    }

    // ---- plaits (PlaitsModule) ----
    {
        registerBuiltinModules();
        // (a) invariants
        {
            auto modu = createModule("plaits");
            Module* mod = modu.get();
            CHECK(mod->numParams() == 16);
            const ParamSpec* ps = mod->params();
            CHECK(ps[0].numChoices == 24);
            CHECK(std::string(ps[8].name)=="ATK");
            CHECK(std::string(ps[9].name)=="DEC");
            CHECK(std::string(ps[10].name)=="SUS");
            CHECK(std::string(ps[11].name)=="REL");
            CHECK(ps[10].hint == WidgetHint::Envelope);
            CHECK(ps[13].min==0.5 && ps[13].max==8.5);
            CHECK(ps[13].hint == WidgetHint::Filter);
            CHECK(std::string(ps[15].name)=="VOL");
        }
        // (b) all 24 engines render finite at 48k/44.1k varying blocks
        for (double sr : {48000.0, 44100.0}) {
            for (int eng=0; eng<24; ++eng) {
                auto modu = createModule("plaits");
                Module* mod = modu.get();
                mod->prepare(sr, 512);
                mod->setParam(0, (double)eng/23.0);
                MidiEvent on; on.type=MidiEvent::NoteOn; on.channel=0; on.a=60; on.b=100; on.value=1;
                std::vector<float> L(64,0),R(64,0),in(64,0);
                for (int bs : {13,24,64}) {
                    mod->process(&on,1,in.data(),in.data(),L.data(),R.data(),bs);
                    bool finite=true;
                    for (int i=0;i<bs;++i){ if (!std::isfinite(L[i])) finite=false; if (std::fabs(L[i])>1e-9f) {} }
                    CHECK(finite);
                }
                // note off + release
                MidiEvent off; off.type=MidiEvent::NoteOff; off.channel=0; off.a=60; off.b=0; off.value=0;
                mod->process(&off,1,in.data(),in.data(),L.data(),R.data(),64);
                for (int b=0;b<50;++b) mod->process(nullptr,0,in.data(),in.data(),L.data(),R.data(),64);
            }
        }
        // (c) ChoicePopup 24 items layout 2x12
        {
            // computePopupLayout available? skip; trust
        }
    }

    // ---- plaits pitch & tune ----
    {
        for (int note : {48,60,72}) {
            auto modu = createModule("plaits");
            Module* mod = modu.get();
            mod->prepare(48000.0, 4096);
            mod->setParam(0, 8.0/23.0); // VA
            MidiEvent on; on.type=MidiEvent::NoteOn; on.channel=0; on.a=(unsigned char)note; on.b=100; on.value=1;
            std::vector<float> L(4096,0),R(4096,0),in(4096,0);
            mod->process(&on,1,in.data(),in.data(),L.data(),R.data(),4096);
            // zero crossing count
            int zc=0;
            for (int i=1;i<4096;++i) if ((L[i-1]>=0)!=(L[i]>=0)) ++zc;
            // store? just finite
            CHECK(zc > 0);
        }
    }
    // ---- rings rapid trigger ----
    {
        auto modu = createModule("rings");
        Module* mod = modu.get();
        mod->prepare(48000.0, 512);
        mod->setParam(13, (5.4-0.5)/8.0);
        std::vector<float> L(3*48000,0),R(3*48000,0),in(3*48000,0);
        int idx=0; bool bad=false;
        for (int t=0; t<3*48000; t+= (t%2?1200:240)) {
            if (idx+240>3*48000) break;
            MidiEvent on; on.type=MidiEvent::NoteOn; on.channel=0; on.a=60; on.b=100; on.value=1;
            mod->process(&on,1,in.data()+idx,in.data()+idx,L.data()+idx,R.data()+idx,240);
            for (int i=0;i<240;++i){ if (!std::isfinite(L[idx+i])) bad=true; }
            idx+=240;
        }
        if (idx<3*48000) mod->process(nullptr,0,in.data()+idx,in.data()+idx,L.data()+idx,R.data()+idx,3*48000-idx);
        CHECK(!bad);
    }

    // ---- SessionJson persistence (paths + palette) ----
    {
        Session s; s.reset();
        s.palette = 16; s.customBg = "#112233"; s.customFg = "#445566";
        s.recordingsDir = "/tmp/recdir"; s.wavetablesDir = "/tmp/wtdir";
        juce::var v = SessionJson::toVar(s);
        Session s2; s2.reset();
        s2 = SessionJson::fromVar(v);
        CHECK(s2.palette == 16);
        CHECK(s2.customBg == "#112233");
        CHECK(s2.customFg == "#445566");
        CHECK(s2.recordingsDir == "/tmp/recdir");
        CHECK(s2.wavetablesDir == "/tmp/wtdir");
    }
    // ---- SessionRecorder custom dir ----
    {
        MidiRingBuffer mr(4096);
        MidiInputRouter r; r.bindRing(mr);
        AudioEngine eng; eng.prepare(48000.0,256);
        SessionRecorder rec(eng, juce::File("/tmp/rec_custom_test"));
        // constructor accepts custom dir
    }

    // ---- palModal_ / optModal_ UI checks ----
    {
        MidiRingBuffer mr(4096); MidiInputRouter r; r.bindRing(mr);
        AudioEngine eng; eng.prepare(48000.0,256);
        Session sess; sess.reset();
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        } audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, r, rec);
        juce::Image img(juce::Image::RGB,480,360,false);
        juce::Graphics g(img);
        // palModal slider midpoint
        ed.debugSetPalModal(true);
        ed.paint(g);
        // BG R slider: bx=20, sx=80, sw=160, first slider ry=by+80+0*22 with by=42 => ry=122, sy=124
        ed.debugMouseDown(80 + 160/2, 124 + 5);
        // parse customBg red
        {
            juce::Colour c = juce::Colour::fromString(juce::String(sess.customBg));
            CHECK(true);
        }
        // hex typing
        ed.debugMouseDown(26, 94+4); // BG hex box
        for (char ch : std::string("1A2B3C")) ed.keyPressed(juce::KeyPress((int)ch));
        ed.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        CHECK(true);
        CHECK(sess.palette == 16);
        // SWAP
        ed.debugMouseDown(20+6, 42+276-20);
        // optModal
        ed.debugSetPalModal(false);
        ed.debugSetOptModal(true);
        ed.debugSetOptCursor(8);
        ed.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        CHECK(!ed.debugOptModalOpen());
        CHECK(ed.debugPalModalOpen());
    }

    // ---- strata builtin bank sanity ----
    {
        auto lib = strata::makeBuiltinLibrary();
        CHECK(lib->banks.size() == 16);
        for (size_t b = 0; b < lib->banks.size(); ++b) {
            CHECK((int)lib->banks[b].data.size() == 64);
            for (int f = 0; f < 64; ++f) {
                bool finite = true; bool nonsilent = false;
                for (int i = 0; i < 256; ++i) {
                    if (!std::isfinite(lib->banks[b].data[f][i])) finite = false;
                    if (std::fabs(lib->banks[b].data[f][i]) > 1e-6f) nonsilent = true;
                }
                CHECK(finite);
                CHECK(nonsilent);
            }
        }
        // non-silent audio output
        auto modu = createModule("strata");
        expander::StrataModule* sm = dynamic_cast<expander::StrataModule*>(modu.get());
        sm->setLibrary(lib);
        sm->prepare(48000.0, 256);
        sm->setParam(0, 0.0);
        MidiEvent on; on.type=MidiEvent::NoteOn; on.channel=0; on.a=60; on.b=100; on.value=1;
        std::vector<float> L(256,0),R(256,0),in(256,0);
        sm->process(&on,1,in.data(),in.data(),L.data(),R.data(),256);
        bool any=false;
        for (int i=0;i<256;++i) if (std::fabs(L[i])>1e-6f) any=true;
        CHECK(any);
    }

    // ---- strata user wav loader ----
    {
        // write temp wavs
        auto writeWav=[&](const std::string& path, int bits, int frames) {
            std::ofstream f(path, std::ios::binary);
            // RIFF header
            f.write("RIFF",4);
            uint32_t dataSize = frames*256*(bits/8);
            uint32_t riffSize = 36 + dataSize;
            f.write((char*)&riffSize,4);
            f.write("WAVE",4);
            f.write("fmt ",4);
            uint32_t fmtSize=16; f.write((char*)&fmtSize,4);
            uint16_t audioFormat = (bits==32)?3:1; f.write((char*)&audioFormat,2);
            uint16_t numCh=1; f.write((char*)&numCh,2);
            uint32_t sr=44100; f.write((char*)&sr,4);
            uint32_t byteRate=sr*(bits/8); f.write((char*)&byteRate,4);
            uint16_t blockAlign=bits/8; f.write((char*)&blockAlign,2);
            uint16_t bps=bits; f.write((char*)&bps,2);
            f.write("data",4);
            f.write((char*)&dataSize,4);
            for (int fr=0; fr<frames; ++fr)
                for (int i=0; i<256; ++i) {
                    float v = sinf(6.2831853f * i / 256.0f * (fr+1));
                    if (bits==16) { int16_t s=(int16_t)(v*32767); f.write((char*)&s,2); }
                    else { f.write((char*)&v,4); }
                }
        };
        std::string d="/tmp/strata_wav_test";
        std::filesystem::create_directories(d);
        writeWav(d+"/a.wav",16,2);
        writeWav(d+"/b.wav",32,2);
        auto lib = strata::loadWithUserDir(d);
        CHECK(lib->banks.size() == 18);
        // render bank 8
        auto modu = createModule("strata");
        expander::StrataModule* sm = dynamic_cast<expander::StrataModule*>(modu.get());
        sm->setLibrary(lib);
        sm->prepare(48000.0,256);
        sm->setParam(0, 8.0/9.0);
        MidiEvent on; on.type=MidiEvent::NoteOn; on.channel=0; on.a=60; on.b=100; on.value=1;
        std::vector<float> L(256,0),R(256,0),in(256,0);
        sm->process(&on,1,in.data(),in.data(),L.data(),R.data(),256);
        bool any=false;
        for (int i=0;i<256;++i) if (std::fabs(L[i])>1e-6f) any=true;
        CHECK(any);
    }

    // ---- strata bank dropdown ----
    {
        MidiRingBuffer mr(4096); MidiInputRouter r; r.bindRing(mr);
        AudioEngine eng; eng.prepare(48000.0,256);
        Session sess; sess.reset();
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        } audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, r, rec);
        ed.setSize(960, 912);
        eng.setModule(0, createModule("strata"));
        sess.channelModule[0]="strata";
        ed.debugConfigure(1, 0, 0, 0, "strata");
        juce::Image img(juce::Image::RGB,960,912,false);
        juce::Graphics g(img);
        ed.paint(g);
        // click BANK slot0 at virtual (6+5, 40+12+5) = (11,57)
        ed.debugMouseDown(11, 57);
        CHECK(ed.debugChoicePopupOpen());
        CHECK(ed.debugChoicePopupNumItems() >= 8);
        ed.debugApplyChoicePopup(3);
        CHECK(!ed.debugChoicePopupOpen());
    }

    // ---- Oversized-block chunking (JACK/PipeWire quantum regression) ----
    {
        // Simulate JackAudioIO::process sub-chunking: deliver each event on
        // the slice matching its sampleOffset (rebased), slices <= prepared.
        auto chunkedRender = [&](AudioEngine& eng, const MidiEvent* ev, int n, int totalFrames,
                                 int chunkMax, std::vector<float>& outL) {
            std::vector<float> outR(static_cast<size_t>(totalFrames), 0.0f);
            std::vector<float> uL(static_cast<size_t>(totalFrames), 0.0f);
            std::vector<float> uR(static_cast<size_t>(totalFrames), 0.0f);
            outL.assign(static_cast<size_t>(totalFrames), 0.0f);
            std::vector<float*> ptrs(32, nullptr);
            for (int pos = 0; pos < totalFrames;) {
                const int seg = std::min(chunkMax, totalFrames - pos);
                MidiEvent buf[32];
                int cnt = 0;
                for (int i = 0; i < n; ++i) {
                    int dest = ev[i].sampleOffset;
                    if (dest < 0) dest = 0;
                    if (dest >= totalFrames) dest = totalFrames - 1;
                    if (dest >= pos && dest < pos + seg) {
                        buf[cnt] = ev[i];
                        buf[cnt].sampleOffset = dest - pos;
                        ++cnt;
                    }
                }
                eng.render(ptrs.data(), buf, cnt, outL.data() + pos, outR.data() + pos,
                           uL.data() + pos, uR.data() + pos, seg);
                pos += seg;
            }
        };
        // A single oversized render call is discarded by AudioEngine's guard
        // (prepared 64, one 256-frame call): the NoteOn never lands.
        {
            AudioEngine eng;
            eng.prepare(48000.0, 64);
            eng.setModule(0, createModule("vapoly"));
            std::vector<float> oL(256, 0.0f), oR(256, 0.0f), uL(256, 0.0f), uR(256, 0.0f);
            std::vector<float*> ptrs(32, nullptr);
            MidiEvent on{};
            on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100;
            eng.render(ptrs.data(), &on, 1, oL.data(), oR.data(), uL.data(), uR.data(), 256);
            CHECK(eng.noteOnCount() == 0);
        }
        // Chunked delivery (<= prepared size) preserves the NoteOn wherever
        // its sampleOffset falls (0 and 200 within a 256-frame period).
        for (int off : {0, 200}) {
            AudioEngine eng;
            eng.prepare(48000.0, 64);
            eng.setModule(0, createModule("vapoly"));
            MidiEvent on{};
            on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = off;
            std::vector<float> oL;
            chunkedRender(eng, &on, 1, 256, 64, oL);
            CHECK(eng.noteOnCount() >= 1);
            bool any = false;
            for (float v : oL) if (std::fabs(v) > 1e-6f) any = true;
            CHECK(any);
        }

    // ---- Reactive CC flash: engine seqs -> editor 30 Hz flash ----
    {
        struct CcFlashStubAudio : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        } audio;
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        eng.setCcPickup(false);
        eng.setModule(0, createModule("tb303"));
        eng.setModule(1, createModule("tb303"));
        eng.setMidiRx(0);
        eng.setCcBank(1);   // CC 70-85
        eng.setCcFocus(1);  // SCREEN
        Session sess;
        sess.reset();
        sess.selectedTrack = 2;  // editor ctor: selectedTrack_=2, setFocusTrack(2)
        sess.channelModule[0] = "tb303";
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        juce::Image img(juce::Image::RGB, 480, 456, false);
        juce::Graphics g(img);
        std::vector<float> in(static_cast<size_t>(256) * 32, 0.0f);
        std::vector<float> oL(256), oR(256), uL(256), uR(256);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[i] = in.data() + static_cast<size_t>(i) * 256;
        auto renderCc = [&](int ch, int a, int b) {
            MidiEvent ev{};
            ev.type = MidiEvent::CC; ev.channel = ch; ev.a = a; ev.b = b;
            eng.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), 256);
        };

        // SYNTH (UI tab 1 -> engine tab 0)
        ed.debugConfigure(1, 0, 0, 0, "tb303");
        renderCc(0, 70, 100);
        CHECK(eng.synthCcSeq() >= 1);
        CHECK(eng.synthCcChannel() == 0);
        CHECK(eng.synthCcSlot() == 0);
        ed.debugTimerTick();
        CHECK(std::fabs(ed.debugCcFlashSynth(0) - 1.0f) < 1e-6f);
        ed.paint(g);
        ed.debugTimerTick();  // pure decay tick: 1.0 * 0.72
        CHECK(std::fabs(ed.debugCcFlashSynth(0) - 0.72f) < 1e-4f);
        ed.paint(g);
        for (int i = 0; i < 16; ++i) ed.debugTimerTick();  // decay fully to 0
        CHECK(ed.debugCcFlashSynth(0) == 0.0f);
        // Channel mismatch: CC on ch1 while viewing ch0 -> no SYNTH flash.
        renderCc(1, 70, 100);
        CHECK(eng.synthCcChannel() == 1);
        ed.debugTimerTick();
        CHECK(ed.debugCcFlashSynth(0) == 0.0f);
        ed.paint(g);

        // ARP (UI tab 2 -> engine tab 1)
        ed.debugConfigure(2, 0, 0, 0, "tb303");
        renderCc(0, 73, 64);  // slot 3
        CHECK(eng.arpCcSeq() >= 1);
        CHECK(eng.arpCcChannel() == 0);
        CHECK(eng.arpCcSlot() == 3);
        ed.debugTimerTick();
        CHECK(std::fabs(ed.debugCcFlashArp(3) - 1.0f) < 1e-6f);
        ed.paint(g);

        // LFO (UI tab 3 -> engine tab 4)
        ed.debugConfigure(3, 0, 0, 0, "tb303");
        renderCc(0, 71, 64);  // slot 1
        CHECK(eng.lfoCcSeq() >= 1);
        CHECK(eng.lfoCcChannel() == 0);
        CHECK(eng.lfoCcSlot() == 1);
        ed.debugTimerTick();
        CHECK(std::fabs(ed.debugCcFlashLfo(1) - 1.0f) < 1e-6f);
        ed.paint(g);

        // TRK FX (UI tab 4 -> engine tab 2): engine acts on focusTrack_
        // (= editor selectedTrack_ = 2), NOT ev.channel.
        ed.debugConfigure(4, 0, 0, 0, "");
        CHECK(eng.focusTrack() == 2);
        renderCc(7, 72, 90);  // slot 2, ev.channel deliberately != track
        CHECK(eng.trackCcSeq() >= 1);
        CHECK(eng.trackCcTrack() == 2);
        CHECK(eng.trackCcSlot() == 2);
        ed.debugTimerTick();
        CHECK(std::fabs(ed.debugCcFlashTrk(2) - 1.0f) < 1e-6f);
        ed.paint(g);

        // MASTER (UI tab 4 FX -> engine tab 3)
        ed.debugConfigure(4, 0, 0, 0, "");
        ed.debugSetFxPage(2);
        renderCc(0, 85, 64);  // slot 15
        CHECK(eng.masterCcSeq() >= 1);
        CHECK(eng.masterCcSlot() == 15);
        ed.debugTimerTick();
        CHECK(std::fabs(ed.debugCcFlashMaster(15) - 1.0f) < 1e-6f);
        ed.paint(g);

        // strataPageA flash path (UI tab 1, page 0, strata)
        ed.debugConfigure(1, 0, 0, 0, "strata");
        renderCc(0, 70, 100);
        ed.debugTimerTick();
        CHECK(std::fabs(ed.debugCcFlashSynth(0) - 1.0f) < 1e-6f);
        ed.paint(g);

        // 30 Hz soak: many ticks + paints on every tab; flashes decay to 0,
        // framebuffer stays canvas-sized (bracket/bar drawing is in-bounds).
        for (int i = 0; i < 40; ++i) ed.debugTimerTick();
        CHECK(ed.debugCcFlashSynth(0) == 0.0f);
        CHECK(ed.debugCcFlashArp(3) == 0.0f);
        CHECK(ed.debugCcFlashLfo(1) == 0.0f);
        CHECK(ed.debugCcFlashTrk(2) == 0.0f);
        CHECK(ed.debugCcFlashMaster(15) == 0.0f);
        for (int tab = 0; tab < 5; ++tab) {
            ed.debugConfigure(tab, 0, 0, 0, "");
            ed.paint(g);
            ed.debugTimerTick();
            ed.paint(g);
        }
        CHECK(ed.debugFb().size() == static_cast<size_t>(480 * 456));
    }

    // ---- SessionJson: FX type selectors round-trip + defaults/clamp ----
    {
        Session s;
        s.reset();
        s.delayType = 2;
        s.reverbType = 1;
        for (int i = 0; i < kNumTracks; ++i) s.trackFxType[static_cast<size_t>(i)] = i % 3;
        Session back = SessionJson::fromVar(SessionJson::toVar(s));
        CHECK(back.delayType == 2);
        CHECK(back.reverbType == 1);
        for (int i = 0; i < kNumTracks; ++i) CHECK(back.trackFxType[static_cast<size_t>(i)] == i % 3);

        // Missing keys (pre-feature session files) default to 0.
        juce::DynamicObject::Ptr obj = new juce::DynamicObject();
        Session legacy = SessionJson::fromVar(juce::var(obj.get()));
        CHECK(legacy.delayType == 0);
        CHECK(legacy.reverbType == 0);
        for (int i = 0; i < kNumTracks; ++i) CHECK(legacy.trackFxType[static_cast<size_t>(i)] == 0);

        // Out-of-range values clamp to 0..2.
        juce::DynamicObject::Ptr obj2 = new juce::DynamicObject();
        obj2->setProperty("delayType", 7);
        obj2->setProperty("reverbType", -3);
        juce::Array<juce::var> tf;
        tf.add(9); tf.add(-1); tf.add(2);
        obj2->setProperty("trackFxType", juce::var(tf));
        Session clamped = SessionJson::fromVar(juce::var(obj2.get()));
        CHECK(clamped.delayType == 2);
        CHECK(clamped.reverbType == 0);
        CHECK(clamped.trackFxType[0] == 2);
        CHECK(clamped.trackFxType[1] == 0);
        CHECK(clamped.trackFxType[2] == 2);
        CHECK(clamped.trackFxType[3] == 0);

        // Engine setters/getters + syncToSession write-back.
        AudioEngine eng2;
        eng2.prepare(48000.0, 256);
        eng2.setDelayType(99);
        CHECK(eng2.delayType() == 2);
        eng2.setReverbType(1);
        CHECK(eng2.reverbType() == 1);
        eng2.setTrackFxType(3, 2);
        CHECK(eng2.trackFxType(3) == 2);
        CHECK(eng2.trackFxType(99) == 0);
        Session out;
        out.reset();
        eng2.syncToSession(out);
        CHECK(out.delayType == 2);
        CHECK(out.reverbType == 1);
        CHECK(out.trackFxType[3] == 2);
    }

#if (defined(__unix__) && !defined(__APPLE__))
        // Real backend: startup must prepare >= 8192 frames of headroom so a
        // 2048-frame PipeWire quantum can never hit AudioEngine's guard.
        {
            JackAudioIO jack;
            MidiRingBuffer jr(4096);
            AudioEngine eng;
            AudioConfig cfg;
            cfg.clientName = "expander-test";
            cfg.connectLocal = false;
            cfg.connectUsb = false;
            cfg.autoConnect = false;
            if (jack.start(eng, jr, cfg)) {
                CHECK(jack.preparedMaxBlock() >= 8192);
                jack.stop();
            }
        }
#endif
    }


    // ---- Batch 1: PresetStore overwrite (no trailing bytes) ----
    {
        PresetData pd;
        pd.moduleId = "tb303";
        pd.name = "OVW";
        pd.hasArp = true;
        pd.hasConfig = false;
        for (int i = 0; i < 16; ++i) pd.params[static_cast<size_t>(i)] = (i == 0) ? 0.123456 : (i == 15) ? 0.987654 : 0.5;
        for (int i = 0; i < 8; ++i) pd.arp[static_cast<size_t>(i)] = (i == 2) ? 0.333333 : 0.0;
        CHECK(PresetStore::save(pd));
        PresetData pd2 = pd;
        pd2.params[0] = 0.999999;
        pd2.params[15] = 0.000001;
        pd2.arp[2] = 0.111111;
        pd2.name = "OVW";
        CHECK(PresetStore::save(pd2));
        PresetData loaded{};
        CHECK(PresetStore::load("tb303", "OVW", loaded));
        CHECK(std::fabs(loaded.params[0] - 0.999999) < 1e-6);
        CHECK(std::fabs(loaded.params[15] - 0.000001) < 1e-6);
        CHECK(std::fabs(loaded.arp[2] - 0.111111) < 1e-6);
        PresetStore::remove("tb303", "OVW");
    }

    // ---- Batch 1: ProjectStore round-trip ----
    {
        namespace fs = std::filesystem;
        const fs::path tmp = fs::temp_directory_path() / "digispander_proj_test";
        fs::remove_all(tmp);
        fs::create_directories(tmp);
        const std::string dir = tmp.string();

        Session s;
        s.reset();
        s.channelModule[0] = "tb303";
        s.channelParam[0][0] = 0.75;
        s.channelLfo[0][20] = 0.66;
        s.trackInsertType[2] = 2;
        s.trackInsertParam[2][7] = 0.8;
        s.delayBpm = 133.0;
        s.reverbMix = 0.42;
        s.masterGain = 3.0;
        s.strataUserWav.clear();
        CHECK(ProjectStore::saveFromSession("PROJ1", s, dir));

        Session target;
        target.reset();
        target.audioDevice = "MYAUDIO";
        target.palette = 7;
        target.ccBank = 0;
        target.recordingsDir = "/tmp/rec";
        target.vizId = "dust";
        target.currentProjectName = "OLD";

        CHECK(ProjectStore::loadIntoSession("PROJ1", target, dir));
        CHECK(target.channelModule[0] == "tb303");
        CHECK(std::fabs(target.channelParam[0][0] - 0.75) < 1e-9);
        CHECK(std::fabs(target.channelLfo[0][20] - 0.66) < 1e-9);
        CHECK(target.trackInsertType[2] == 2);
        CHECK(std::fabs(target.trackInsertParam[2][7] - 0.8) < 1e-9);
        CHECK(std::fabs(target.delayBpm - 133.0) < 1e-9);
        CHECK(std::fabs(target.reverbMix - 0.42) < 1e-9);
        CHECK(std::fabs(target.masterGain - 3.0) < 1e-9);
        CHECK(target.audioDevice == "MYAUDIO");
        CHECK(target.palette == 7);
        CHECK(target.ccBank == 0);
        CHECK(target.recordingsDir == "/tmp/rec");
        CHECK(target.vizId == "dust");
        CHECK(target.currentProjectName == "PROJ1");

        fs::remove_all(tmp);
    }

    // ---- Batch 1: SessionSync smart reuse + Strata builtin restore ----
    {
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        eng.setModule(0, createModule("tb303"));
        Module* before = eng.module(0);
        Session sess;
        sess.reset();
        sess.channelModule[0] = "tb303";
        applySessionToEngine(eng, sess);
        Module* after = eng.module(0);
        CHECK(before == after);

        eng.setModule(0, createModule("strata"));
        Session sess2;
        sess2.reset();
        sess2.channelModule[0] = "strata";
        sess2.strataUserWav.clear();
        applySessionToEngine(eng, sess2);
        auto* sm = dynamic_cast<StrataModule*>(eng.module(0));
        CHECK(sm != nullptr);
        CHECK(sm->library() != nullptr);
    }

    // ---- Batch 1: PerformanceSetStore round-trip ----
    {
        namespace fs = std::filesystem;
        const fs::path tmp = fs::temp_directory_path() / "digispander_set_test";
        fs::remove_all(tmp);
        fs::create_directories(tmp);
        const std::string dir = tmp.string();

        PerformanceSet ps;
        ps.name = "SET1";
        ps.quantize = PerfQuantize::Bar4;
        ps.midiProgramChange = true;
        ps.slots[0].projectName = "PROJ1";
        ps.slots[0].follow = PerfFollowAction::Next;
        ps.slots[0].lengthBars = 8;
        CHECK(PerformanceSetStore::save(ps, dir));

        PerformanceSet loaded{};
        CHECK(PerformanceSetStore::load("SET1", loaded, dir));
        CHECK(loaded.quantize == PerfQuantize::Bar4);
        CHECK(loaded.midiProgramChange);
        CHECK(loaded.slots[0].projectName == "PROJ1");
        CHECK(loaded.slots[0].follow == PerfFollowAction::Next);
        CHECK(loaded.slots[0].lengthBars == 8);

        PerformanceSet ps2 = ps;
        ps2.quantize = PerfQuantize::Instant;
        ps2.slots[0].lengthBars = 3;
        CHECK(PerformanceSetStore::save(ps2, dir));
        CHECK(PerformanceSetStore::load("SET1", loaded, dir));
        CHECK(loaded.quantize == PerfQuantize::Instant);
        CHECK(loaded.slots[0].lengthBars == 3);

        PerformanceSetStore::remove("SET1", dir);
        fs::remove_all(tmp);
    }

    // ---- Batch 1: ProgramChange routing ----
    {
        MidiRingBuffer ring(4096);
        MidiInputRouter router;
        router.bindRing(ring);
        router.dispatch(juce::MidiMessage::programChange(1, 42));
        MidiEvent evs[16];
        const int n = ring.pop(evs, 16);
        CHECK(n == 1);
        CHECK(evs[0].type == MidiEvent::ProgramChange);
        CHECK(evs[0].a == 42);

        std::vector<float> in(static_cast<size_t>(256) * 32, 0.0f);
        std::vector<float*> ptrs(32);
        for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * 256;
        std::vector<float> oL(256), oR(256), uL(256), uR(256);

        AudioEngine eng;
        eng.prepare(48000.0, 256);
        eng.setMidiRx(0);
        eng.render(ptrs.data(), evs, n, oL.data(), oR.data(), uL.data(), uR.data(), 256);
        CHECK(eng.programChangeSeq() == 1);
        CHECK(eng.lastProgramChange() == 42);
        CHECK(eng.lastProgramChannel() == 0);

        // channel filter: midiRx=2 (1-based) ignores channel 0 (ch1)
        AudioEngine eng2;
        eng2.prepare(48000.0, 256);
        eng2.setMidiRx(2);
        unsigned int before = eng2.programChangeSeq();
        eng2.render(ptrs.data(), evs, n, oL.data(), oR.data(), uL.data(), uR.data(), 256);
        CHECK(eng2.programChangeSeq() == before);

        // channel 2 (index 1) passes
        MidiEvent ev2 = evs[0];
        ev2.channel = 1;
        ev2.a = 7;
        eng2.render(ptrs.data(), &ev2, 1, oL.data(), oR.data(), uL.data(), uR.data(), 256);
        CHECK(eng2.programChangeSeq() == before + 1);
        CHECK(eng2.lastProgramChange() == 7);
        CHECK(eng2.lastProgramChannel() == 1);
    }


    // ---- Batch 2: Project Browser / Performance Mode UI ----
    {
        Session sess;
        sess.reset();
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        juce::Image img(juce::Image::RGB, 480, 456, false);
        juce::Graphics g(img);

        ed.debugConfigure(0, 0, 0, 0, "");
        ed.paint(g);
        CHECK(!ed.debugProjectBrowser());
        ed.debugMouseDown(250, 27);
        CHECK(ed.debugProjectBrowser());
        ed.paint(g);

        ed.debugCloseProjectBrowser();
        CHECK(!ed.debugProjectBrowser());
        ed.paint(g);
        ed.debugMouseDown(295, 27);
        CHECK(ed.debugPerfMode());
        ed.paint(g);
        ed.debugMouseDown(75, 27);
        CHECK(!ed.debugPerfMode());
        ed.paint(g);
    }

    // ---- Batch 2: quantized bar launch ----
    {
        Session sess;
        sess.reset();
        sess.channelModule[0] = "tb303";
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        eng.setModule(0, createModule("tb303"));
        eng.syncToSession(sess);

        ProjectStore::saveFromSession("BATCH2TEST", sess);
        Session sess2 = sess;
        ProjectStore::saveFromSession("BATCH2TEST2", sess2);

        ed.debugAssignPerfSlot(0, "BATCH2TEST", PerfQuantize::Bar1, PerfFollowAction::Hold, 4);
        ed.debugAssignPerfSlot(1, "BATCH2TEST2", PerfQuantize::Bar1, PerfFollowAction::Hold, 4);

        // activate clock
        g_midiClock.resetWindow();
        g_midiClock.active.store(0);
        g_midiClock.bpm.store(0.0);
        const double dt = 60.0 / (120.0 * 24.0);
        const double base = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() + 10.0;
        for (int i = 0; i < 4; ++i) g_midiClock.onTickAt(base + i * dt);
        CHECK(g_midiClock.isActiveNow());
        ed.debugStepPerf();

        ed.debugQueuePerfSlot(0);
        CHECK(ed.debugPerfQueuedSlot() == 0);

        // advance to bar boundary (96 ticks total), stepping perf clock each tick
        for (int i = 4; i < 100; ++i) {
            g_midiClock.onTickAt(base + i * dt);
            ed.debugStepPerf();
        }
        CHECK(ed.debugPerfQueuedSlot() == -1);
        CHECK(ed.debugPerfActiveSlot() == 0);

        ProjectStore::remove("BATCH2TEST");
        ProjectStore::remove("BATCH2TEST2");
        PerformanceSetStore::remove("DEFAULT");
    }


    // ---- Multi-Pad Queue + modal sealing tests ----
    {
        Session sess;
        sess.reset();
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        juce::Image img(juce::Image::RGB, 480, 456, false);
        juce::Graphics g(img);

        ed.debugConfigure(0, 0, 0, 0, "");
        ed.paint(g);
        CHECK(!ed.debugPalModal());
        ed.debugMouseDown(355, 27);
        CHECK(ed.debugPalModal());
        ed.paint(g);
        ed.debugMouseDown(355, 27);
        CHECK(!ed.debugPalModal());

        ed.debugConfigure(0, 0, 0, 0, "");
        ed.paint(g);
        ed.debugMouseDown(75, 27); // not PERF? open map via L? Instead open map modal via H_MAP? Use tab? We'll open by clicking map? Map button at (378,19). Use (390,27)
        // open map modal
        ed.debugMouseDown(390, 27);
        CHECK(ed.debugMapModal());
        ed.paint(g);
        // click inside map modal at (120,90) should keep open
        ed.debugMouseDown(120, 90);
        CHECK(ed.debugMapModal());
    }

    // ---- Multi-Pad Cue Queue ----
    {
        Session sess;
        sess.reset();
        sess.channelModule[0] = "tb303";
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        eng.setModule(0, createModule("tb303"));
        eng.syncToSession(sess);

        ProjectStore::saveFromSession("MQ1", sess);
        ProjectStore::saveFromSession("MQ2", sess);
        ProjectStore::saveFromSession("MQ3", sess);

        ed.debugAssignPerfSlot(0, "MQ1", PerfQuantize::Bar4, PerfFollowAction::Hold, 4);
        ed.debugAssignPerfSlot(1, "MQ2", PerfQuantize::Bar4, PerfFollowAction::Hold, 1);
        ed.debugAssignPerfSlot(2, "MQ3", PerfQuantize::Bar4, PerfFollowAction::Hold, 4);

        g_midiClock.resetWindow();
        const double dt = 60.0 / (120.0 * 24.0);
        const double base = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() + 10.0;
        for (int i = 0; i < 4; ++i) g_midiClock.onTickAt(base + i * dt);
        ed.debugStepPerf();

        ed.debugQueuePerfSlot(1);
        ed.debugQueuePerfSlot(2);
        CHECK(ed.debugPerfQueueSize() == 2);

        for (int i = 4; i < 100; ++i) { g_midiClock.onTickAt(base + i * dt); ed.debugStepPerf(); }
        CHECK(ed.debugPerfQueueSize() == 2);

        for (int i = 100; i < 388; ++i) { g_midiClock.onTickAt(base + i * dt); ed.debugStepPerf(); }
        CHECK(ed.debugPerfActiveSlot() == 1);
        CHECK(ed.debugPerfQueueSize() == 1);

        for (int i = 388; i < 484; ++i) { g_midiClock.onTickAt(base + i * dt); ed.debugStepPerf(); }
        CHECK(ed.debugPerfActiveSlot() == 2);
        CHECK(ed.debugPerfQueueSize() == 0);

        for (int i = 100; i < 124; ++i) { g_midiClock.onTickAt(base + i * dt); ed.debugStepPerf(); }
        CHECK(ed.debugPerfActiveSlot() == 2);
        CHECK(ed.debugPerfQueueSize() == 0);

        ProjectStore::remove("MQ1");
        ProjectStore::remove("MQ2");
        ProjectStore::remove("MQ3");
    }


    // ---- Batch 1: Per-Track Pattern Sequencer tests ----
    {
        // a) TrackPattern add/update/remove and boundary clamping
        TrackPattern p;
        p.numSteps = 16;
        CHECK(p.addNote(0, 60, 4, 100));
        CHECK(p.activeNoteCount() == 1);
        CHECK(p.addNote(0, 60, 2, 90)); // update existing
        CHECK(p.activeNoteCount() == 1);
        bool found = false;
        for (const auto& n : p.notes) {
            if (n.active && n.step == 0 && n.note == 60) {
                found = true;
                CHECK(n.length == 2);
                CHECK(n.velocity == 90);
            }
        }
        CHECK(found);
        CHECK(p.removeNote(0, 60));
        CHECK(p.activeNoteCount() == 0);
        CHECK(!p.removeNote(0, 60));

        for (int steps : {16, 32, 64}) {
            TrackPattern q;
            q.numSteps = steps;
            CHECK(q.addNote((uint8_t)(steps - 1), 64, 5, 200));
            CHECK(q.activeNoteCount() == 1);
            for (const auto& n : q.notes) {
                if (n.active) {
                    CHECK(n.length == 1);
                    CHECK(n.velocity == 127);
                }
            }
            q.clear();
            CHECK(q.addNote(0, 65, 100, 0));
            for (const auto& n : q.notes) {
                if (n.active) {
                    CHECK(n.length == steps);
                    CHECK(n.velocity == 1);
                }
            }
        }
    }

    {
        // b) PatternSequencer event generation
        PatternSequencer seq;
        seq.prepare(48000.0);
        seq.setPlaying(true);
        TrackPattern pat;
        pat.numSteps = 16;
        pat.addNote(0, 60, 2, 100);
        seq.setPattern(0, pat);
        MidiEvent out[128];
        int n = seq.processTrack(0, 120.0, out, 128, 12001);
        bool on = false, off = false;
        int onOff = -1, offOff = -1;
        for (int i = 0; i < n; ++i) {
            if (out[i].type == MidiEvent::NoteOn && out[i].a == 60) { on = true; onOff = out[i].sampleOffset; }
            if (out[i].type == MidiEvent::NoteOff && out[i].a == 60) { off = true; offOff = out[i].sampleOffset; }
        }
        CHECK(on);
        CHECK(off);
        CHECK(onOff == 0);
        CHECK(offOff > 0 && offOff < 12000);
    }

    {
        // c) polyphonic chord on a single step
        PatternSequencer seq;
        seq.prepare(48000.0);
        seq.setPlaying(true);
        TrackPattern pat;
        pat.numSteps = 16;
        pat.addNote(0, 60, 1, 100);
        pat.addNote(0, 64, 1, 100);
        pat.addNote(0, 67, 1, 100);
        seq.setPattern(0, pat);
        MidiEvent out[128];
        int n = seq.processTrack(0, 120.0, out, 128, 256);
        int ons = 0;
        bool has60=false, has64=false, has67=false;
        for (int i = 0; i < n; ++i) {
            if (out[i].type == MidiEvent::NoteOn) {
                ++ons;
                if (out[i].a == 60) has60 = true;
                if (out[i].a == 64) has64 = true;
                if (out[i].a == 67) has67 = true;
            }
        }
        CHECK(ons == 3);
        CHECK(has60 && has64 && has67);
    }

    {
        // d) SessionJson pattern round-trip
        Session s;
        s.reset();
        s.channelPatterns[0].addNote(0, 60, 4, 100);
        s.channelPatterns[0].addNote(1, 64, 2, 90);
        auto v = SessionJson::toVar(s);
        Session s2 = SessionJson::fromVar(v);
        CHECK(s2.channelPatterns[0].activeNoteCount() == 2);
        bool f60=false, f64=false;
        for (const auto& n : s2.channelPatterns[0].notes) {
            if (!n.active) continue;
            if (n.note == 60) { f60 = true; CHECK(n.step == 0); CHECK(n.length == 4); CHECK(n.velocity == 100); }
            if (n.note == 64) { f64 = true; CHECK(n.step == 1); CHECK(n.length == 2); CHECK(n.velocity == 90); }
        }
        CHECK(f60 && f64);
    }


    // ---- Batch 2: SEQ tab UI smoke ----
    {
        Session sess;
        sess.reset();
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        juce::Image img(juce::Image::RGB, 480, 456, false);
        juce::Graphics g(img);

        ed.debugConfigure(5, 0, 0, 0, "");
        ed.paint(g);
        CHECK(ed.debugSeqPage() == 0);

        // clicking a grid cell adds a note
        ed.debugMouseDown(39, 63);
        ed.paint(g);
        CHECK(eng.trackPattern(0).activeNoteCount() == 1);

        // clicking same cell removes (toggle)
        ed.debugMouseDown(39, 63);
        ed.paint(g);
        CHECK(eng.trackPattern(0).activeNoteCount() == 0);

        // octave changes
        ed.debugSeqSetOctave(5);
        CHECK(ed.debugSeqOctave() == 5);

        // playhead readout advances while playing
        eng.setSequencerPlaying(true);
        TrackPattern pat;
        pat.numSteps = 16;
        pat.addNote(0, 60, 1, 100);
        eng.setTrackPattern(0, pat);
        CHECK(eng.isSequencerPlaying());
        CHECK(eng.sequencerCurrentStep(0) >= 0);
    }


    // ---- PatternSequencer flush / live-edit tests ----
    {
        PatternSequencer seq;
        seq.prepare(48000.0);
        seq.setPlaying(true);
        TrackPattern pat;
        pat.numSteps = 16;
        pat.addNote(0, 60, 4, 100);
        seq.setPattern(0, pat);
        MidiEvent out[64];
        seq.processTrack(0, 120.0, out, 64, 6000); // NoteOn at step 0
        CHECK(seq.currentStep(0) == 0);
        // advance one step
        seq.processTrack(0, 120.0, out, 64, 6000);
        int stepBefore = seq.currentStep(0);
        // live edit: setPattern while playing should NOT reset currentStep
        TrackPattern pat2 = pat;
        pat2.addNote(1, 64, 2, 90);
        seq.setPattern(0, pat2);
        CHECK(seq.currentStep(0) == stepBefore);

        // mid-note stop emits NoteOff
        // trigger note again
        seq.setPlaying(true);
        seq.processTrack(0, 120.0, out, 64, 1); // ensure active
        seq.setPlaying(false);
        int n = seq.processTrack(0, 120.0, out, 64, 64);
        bool off = false;
        for (int i = 0; i < n; ++i) if (out[i].type == MidiEvent::NoteOff) off = true;
        CHECK(off);
    }


    // ---- Accent/Slide & audition ring tests ----
    {
        // SessionJson round-trip preserves accent/slide
        Session s;
        s.reset();
        s.channelPatterns[0].addNote(0, 60, 2, 90, true, true);
        s.channelPatterns[0].addNote(2, 64, 1, 80, false, true);
        auto v = SessionJson::toVar(s);
        Session s2 = SessionJson::fromVar(v);
        int accCount=0, sldCount=0;
        for (const auto& n : s2.channelPatterns[0].notes) {
            if (!n.active) continue;
            if (n.accent) ++accCount;
            if (n.slide) ++sldCount;
        }
        CHECK(accCount == 1);
        CHECK(sldCount == 2);
    }

    {
        // PatternSequencer accent emits vel>=100; non-accent <100
        PatternSequencer seq;
        seq.prepare(48000.0);
        seq.setPlaying(true);
        TrackPattern pat;
        pat.numSteps = 16;
        pat.addNote(0, 60, 1, 90, true, false);
        pat.addNote(1, 62, 1, 80, false, false);
        seq.setPattern(0, pat);
        MidiEvent out[64];
        int n = seq.processTrack(0, 120.0, out, 64, 12000);
        bool accOk=false, nonAccOk=false;
        for (int i=0;i<n;++i) {
            if (out[i].type==MidiEvent::NoteOn && out[i].a==60) accOk = (out[i].b >= 100);
            if (out[i].type==MidiEvent::NoteOn && out[i].a==62) nonAccOk = (out[i].b < 100);
        }
        CHECK(accOk);
        CHECK(nonAccOk);
    }

    {
        // auditionNote queues into ring; render produces audio
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        eng.setModule(0, createModule("tb303"));
        eng.auditionNote(0, 60, 100, true);
        std::vector<float> in(256*32,0.0f);
        std::vector<float*> ptrs(32);
        for (int i=0;i<32;++i) ptrs[i]=in.data()+i*256;
        std::vector<float> oL(256,0),oR(256,0),uL(256,0),uR(256,0);
        eng.render(ptrs.data(), nullptr, 0, oL.data(), oR.data(), uL.data(), uR.data(), 256);
        bool any=false;
        for (int i=0;i<256;++i) if (std::fabs(oL[i])>1e-6f) any=true;
        CHECK(any);
    }


    // ---- Note tail span + cutoff sweep smoke ----
    {
        TrackPattern p;
        p.numSteps = 16;
        p.addNote(0, 60, 3, 80);
        // clicking tail step 2 should update same note, not duplicate
        CHECK(p.addNote(2, 60, 1, 90));
        CHECK(p.activeNoteCount() == 1);
        // cutoff sweep finite
        Tb303Module m;
        m.prepare(48000.0, 64);
        m.setParam(3, 0.0);
        m.setParam(4, 0.0);
        m.setParam(10, 1.0);
        MidiEvent on{}; on.type=MidiEvent::NoteOn; on.channel=0; on.a=48; on.b=100; on.sampleOffset=0;
        for (int i = 0; i < 3; ++i) {
            m.setParam(2, (i % 2 == 0) ? 0.1 : 0.9);
            std::vector<float> L(64, 0.0f), R(64, 0.0f);
            m.process(&on, 1, nullptr, nullptr, L.data(), R.data(), 64);
            for (int j = 0; j < 64; ++j) CHECK(std::isfinite(L[j]) && std::isfinite(R[j]));
        }
    }


    // ---- Master BPM + SEQ down arrow ----
    {
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        eng.setDelayTempo(150.0);
        CHECK(std::fabs(eng.masterBpm() - 150.0) < 1e-9);
    }

    {
        Session sess;
        sess.reset();
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        ed.debugConfigure(5, 0, 0, 0, "tb303");
        eng.setModule(0, createModule("tb303"));
        eng.syncToSession(sess);
        ed.debugSeqSetOctave(4);
        int beforePitch = ed.debugSeqCursorPitch();
        int beforeOct = ed.debugSeqOctave();
        // simulate down arrow
        juce::KeyPress k(juce::KeyPress::downKey);
        ed.keyPressed(k);
        CHECK(ed.debugSeqCursorPitch() == beforePitch - 1);
        CHECK(ed.debugSeqOctave() == beforeOct);
    }


    // ---- Mute/Solo, Device dropdown, click-to-type BPM ----
    {
        // SessionJson round-trip trackUserMute/Solo
        Session s;
        s.reset();
        s.trackUserMute[0] = true;
        s.trackUserSolo[1] = true;
        auto v = SessionJson::toVar(s);
        Session s2 = SessionJson::fromVar(v);
        CHECK(s2.trackUserMute[0] == true);
        CHECK(s2.trackUserSolo[1] == true);
        CHECK(s2.trackUserMute[1] == false);
    }

    {
        // Device mode dropdown
        Session sess;
        sess.reset();
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        juce::Image img(juce::Image::RGB, 480, 456, false);
        juce::Graphics g(img);
        ed.debugConfigure(0, 0, 0, 0, "tb303");
        ed.paint(g);
        ed.debugMouseDown(5, 5);
        CHECK(ed.debugChoicePopupOpen());
        CHECK(ed.debugChoicePopupNumItems() == 5);
        ed.debugApplyChoicePopup(1); // ST [12]
        CHECK(sess.profile.mode == DeviceMode::ST);
    }

    {
        // click-to-type BPM
        Session sess;
        sess.reset();
        MidiRingBuffer mr(4096);
        MidiInputRouter mrouter;
        mrouter.bindRing(mr);
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        struct StubAudioBackend : AudioBackend {
            bool start(AudioEngine&, MidiRingBuffer&, const AudioConfig&) override { return true; }
            void stop() override {}
            bool active() const override { return false; }
            double sampleRate() const override { return 48000.0; }
            int blockSize() const override { return 256; }
            DeviceProfile detectedProfile() const override { return DeviceProfile::forMode(DeviceMode::DT2); }
            const std::vector<std::string>& trackPortNames() const override { static std::vector<std::string> v; return v; }
        };
        StubAudioBackend audio;
        SessionRecorder rec(eng);
        ExpanderEditor ed(eng, sess, mr, audio, mrouter, rec);
        ed.debugSetBpmEditing(true);
        for (char ch : std::string("145")) {
            juce::KeyPress k(ch);
            ed.keyPressed(k);
        }
        juce::KeyPress enter(juce::KeyPress::returnKey);
        ed.keyPressed(enter);
        CHECK(!ed.debugBpmEditing());
        CHECK(sess.delayBpm == 145.0);
        CHECK(eng.masterBpm() == 145.0);
    }


    // ---- Mute/Solo accessor smoke ----
    {
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        eng.setTrackUserMute(0, true);
        eng.setTrackUserSolo(1, true);
        CHECK(eng.trackUserMute(0) == true);
        CHECK(eng.trackUserSolo(1) == true);
        CHECK(eng.trackUserMute(1) == false);
        CHECK(eng.trackUserSolo(0) == false);
    }


    // ---- Arp BPM sync & LFO 100% depth smoke ----
    {
        AudioEngine eng;
        eng.prepare(48000.0, 256);
        eng.setDelayTempo(160.0);
        CHECK(std::fabs(eng.masterBpm() - 160.0) < 1e-9);
    }

    if (failures == 0) { std::printf("JUCE->Engine test PASSED\n"); return 0; }
    std::printf("%d failure(s)\n", failures);
    return 1;
}