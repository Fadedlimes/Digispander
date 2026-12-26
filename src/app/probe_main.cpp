#include <cstdio>
#include <cstring>
#include <chrono>
#include <thread>

#include "JackAudioIO.h"
#include "MidiInputRouter.h"
#include "MidiRingBuffer.h"
#include "ModulePlugin.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"

using namespace expander;

static int runMidiDebug() {
    std::printf("=== MIDI debug (raw bytes, 10s) ===\n");
    MidiInputRouter::setVerbose(true);
    const auto devs = MidiInputRouter::availableDevices();
    std::printf("JUCE getAvailableDevices(): %d device(s)\n", devs.size());
    for (const auto& d : devs)
        std::printf("  name='%s' id='%s'\n", d.name.toRawUTF8(), d.identifier.toRawUTF8());

    juce::String chosen;
    for (const auto& d : devs) {
        if (d.name.containsIgnoreCase("Digitakt")) { chosen = d.identifier; break; }
    }
    if (chosen.isEmpty() && !devs.isEmpty()) chosen = devs[0].identifier;
    if (chosen.isEmpty()) { std::printf("no MIDI device to open\n"); return 1; }

    MidiRingBuffer ring(4096);
    MidiInputRouter router;
    if (!router.start(ring, chosen)) {
        std::printf("failed to open MIDI device '%s'\n", chosen.toRawUTF8());
        return 1;
    }
    std::printf("opened '%s'; triggering notes/CCs now...\n", chosen.toRawUTF8());
    std::fflush(stdout);

    const int seconds = 10;
    for (int s = 0; s < seconds * 100; ++s) {
        MidiEvent evs[256];
        const int n = ring.pop(evs, 256);
        for (int i = 0; i < n; ++i) {
            const char* t = "?";
            switch (evs[i].type) {
                case MidiEvent::NoteOn: t = "NOTEON"; break;
                case MidiEvent::NoteOff: t = "NOTEOFF"; break;
                case MidiEvent::CC: t = "CC"; break;
                case MidiEvent::PitchBend: t = "PITCH"; break;
                case MidiEvent::Aftertouch: t = "AFTER"; break;
                case MidiEvent::ProgramChange: t = "PROG"; break;
            }
            std::printf("  [%s] ch=%d a=%d b=%d val=%.3f\n",
                        t, evs[i].channel + 1, evs[i].a, evs[i].b, evs[i].value);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    router.stop();
    std::printf("=== MIDI debug end ===\n");
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && (std::strcmp(argv[1], "--midi") == 0 || std::strcmp(argv[1], "--midi-log") == 0))
        return runMidiDebug();

    std::printf("=== Digispander --probe ===\n");
    registerBuiltinModules();
    const int np = loadModulePlugins(defaultPluginDir());
    std::printf("modules: builtins + %d plugin(s)\n", np);
    for (const auto& id : moduleIds()) std::printf("  module: %s\n", id.c_str());

    std::printf("MIDI inputs:\n");
    const auto midiDevs = MidiInputRouter::availableDevices();
    if (midiDevs.isEmpty()) std::printf("  (none)\n");
    for (const auto& d : midiDevs)
        std::printf("  MIDI: %s  [%s]\n", d.name.toRawUTF8(), d.identifier.toRawUTF8());

    AudioEngine engine;
    MidiRingBuffer midi(4096);
    JackAudioIO jack;
    AudioConfig cfg;
    cfg.overwitchClient = "Digitakt II";
    cfg.autoDetectProfile = true;
    if (!jack.start(engine, midi, cfg)) {
        std::printf("JACK: not available (is overwitch-service running?)\n");
        return 1;
    }
    const DeviceProfile p = jack.detectedProfile();
    std::printf("JACK: %g Hz, block %d, xruns %lu, connects %d\n",
                jack.sampleRate(), jack.blockSize(), jack.xruns(), jack.connects());
    for (const auto& c : jack.connections()) std::printf("  connect: %s\n", c.c_str());
    std::printf("device: %s  trackInputs=%d activeChannels=%d stereo=%d\n",
                p.label(), p.trackInputs, p.activeChannels, p.stereoTracks ? 1 : 0);
    std::printf("Overwitch output ports seen: %zu\n", jack.trackPortNames().size());
    for (size_t i = 0; i < jack.trackPortNames().size() && i < 44; ++i)
        std::printf("  out[%zu]: %s\n", i, jack.trackPortNames()[i].c_str());
    std::printf("=== probe end ===\n");
    jack.stop();
    return 0;
}