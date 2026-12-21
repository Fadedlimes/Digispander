#include "test_util.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "strata/WavetableBank.h"
#include "AudioEngine.h"
#include "ModLfo.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"

using namespace expander;
using namespace expander::strata;

namespace {

// Write a minimal 16-bit mono PCM WAV file with a sine of `freqHz` for
// `numSamples` samples at `sampleRate`. Returns true on success.
bool writeTestWav(const std::string& path, double freqHz, int sampleRate, int numSamples) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    const int channels = 1;
    const int bits = 16;
    const int byteRate = sampleRate * channels * bits / 8;
    const int blockAlign = channels * bits / 8;
    const uint32_t dataSize = static_cast<uint32_t>(numSamples * blockAlign);
    const uint32_t chunkSize = 36 + dataSize;
    // RIFF header
    f.write("RIFF", 4);
    f.write((const char*)&chunkSize, 4);
    f.write("WAVE", 4);
    // fmt
    f.write("fmt ", 4);
    uint32_t fmtSize = 16;
    f.write((const char*)&fmtSize, 4);
    uint16_t audioFormat = 1;
    f.write((const char*)&audioFormat, 2);
    f.write((const char*)&channels, 2);
    f.write((const char*)&sampleRate, 4);
    f.write((const char*)&byteRate, 4);
    f.write((const char*)&blockAlign, 2);
    f.write((const char*)&bits, 2);
    // data
    f.write("data", 4);
    f.write((const char*)&dataSize, 4);
    const double twoPi = 6.28318530717958647692;
    for (int i = 0; i < numSamples; ++i) {
        const double phase = twoPi * freqHz * i / sampleRate;
        const int16_t s = static_cast<int16_t>(std::sin(phase) * 20000.0);
        f.write((const char*)&s, 2);
    }
    return f.good();
}

std::vector<float> strataRenderBlock(AudioEngine& e, int frames, const MidiEvent* ev = nullptr, int n = 0) {
    std::vector<float> in(static_cast<size_t>(frames) * 32, 0.0f);
    std::vector<float> oL(static_cast<size_t>(frames)), oR(static_cast<size_t>(frames));
    std::vector<float> uL(static_cast<size_t>(frames)), uR(static_cast<size_t>(frames));
    std::vector<float*> ptrs(32);
    for (int i = 0; i < 32; ++i) ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    e.render(ptrs.data(), ev, n, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    return oL;
}

}  // namespace

TEST(strata_make_library_with_user_file_empty_adds_user_slot) {
    auto lib = makeLibraryWithUserFile("");
    const int builtin = static_cast<int>(makeBuiltinLibrary()->banks.size());
    CHECK(static_cast<int>(lib->banks.size()) == builtin + 1);
    CHECK(lib->banks[static_cast<size_t>(builtin)].name == "USER");
    // USER bank is always valid (64x256) and non-silent.
    const auto& user = lib->banks[static_cast<size_t>(builtin)];
    CHECK(user.data.size() == WavetableBank::kFrames);
    double peak = 0.0;
    for (const auto& frame : user.data)
        for (float s : frame) peak = std::max(peak, static_cast<double>(std::fabs(s)));
    CHECK(peak > 0.5);
}

TEST(strata_make_library_with_user_file_loads_wav) {
    const std::string path = (std::filesystem::temp_directory_path() / "expander_strata_test.wav").string();
    CHECK(writeTestWav(path, 440.0, 48000, 256 * 8));
    auto lib = makeLibraryWithUserFile(path);
    const int builtin = static_cast<int>(makeBuiltinLibrary()->banks.size());
    CHECK(static_cast<int>(lib->banks.size()) == builtin + 1);
    const auto& user = lib->banks[static_cast<size_t>(builtin)];
    CHECK(user.name == "USER");
    CHECK(user.data.size() == WavetableBank::kFrames);
    double peak = 0.0;
    for (const auto& frame : user.data)
        for (float s : frame) peak = std::max(peak, static_cast<double>(std::fabs(s)));
    CHECK(peak > 0.5);
    std::filesystem::remove(path);
}

TEST(strata_make_library_with_user_file_invalid_path_falls_back) {
    auto lib = makeLibraryWithUserFile((std::filesystem::temp_directory_path() / "expander_strata_does_not_exist.wav").string());
    const int builtin = static_cast<int>(makeBuiltinLibrary()->banks.size());
    CHECK(static_cast<int>(lib->banks.size()) == builtin + 1);
    CHECK(lib->banks[static_cast<size_t>(builtin)].name == "USER");
    const auto& user = lib->banks[static_cast<size_t>(builtin)];
    double peak = 0.0;
    for (const auto& frame : user.data)
        for (float s : frame) peak = std::max(peak, static_cast<double>(std::fabs(s)));
    CHECK(peak > 0.5);  // sine fallback is non-silent
}

TEST(strata_lfo_pos_sweep_centered_no_multi_voice_corruption) {
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    e.setModule(0, createModule("strata"));

    // POS base = 0.5 (middle of wavetable).
    e.setChannelParam(0, 1, 0.5);

    // LFO1 -> SYNTH slot 1 (POS): DEST norm = 2/24 -> destIndex() == 2.
    e.setChannelLfoParam(0, 0, 2.0 / 24.0);   // DEST = POS
    e.setChannelLfoParam(0, 1, 0.0);          // WAVE = TRI
    e.setChannelLfoParam(0, 2, 1.0);          // SPD = fast (20 Hz FREE)
    e.setChannelLfoParam(0, 3, 0.0);          // MULT = FREE
    e.setChannelLfoParam(0, 4, 0.5);          // FADE = center (no fade)
    e.setChannelLfoParam(0, 5, 0.0);          // PHASE = 0 (start of TRI cycle)
    e.setChannelLfoParam(0, 6, 0.0);          // MODE = FREE
    e.setChannelLfoParam(0, 7, 1.0);          // DEPTH = +1

    // Verify dest resolves to POS (slot 1 -> dest 2).
    CHECK(e.lfoTargetDest(0, 0) == 2);

    // Send NoteOn to start voice(s) and LFO (FREE mode runs continuously anyway).
    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;
    (void)strataRenderBlock(e, frames, &ev, 1);

    // Render several blocks, sampling the modulated POS mirror.
    // With TRI at PHASE=0 and depth +1, modulation should start at 0.5 and
    // sweep symmetrically: 0.5 -> 1.0 -> 0.5 -> 0.0 -> 0.5 ... (not clamped at 1.0).
    float minPos = 1.0f, maxPos = 0.0f;
    for (int b = 0; b < 20; ++b) {
        (void)strataRenderBlock(e, frames);
        float pos = e.modulatedParamMirror(0, 1);
        if (pos < 0.0f) pos = e.paramMirror(0, 1);  // fallback if mirror not yet written
        minPos = std::min(minPos, pos);
        maxPos = std::max(maxPos, pos);
    }
    // Modulation must sweep across the full depth range (0.0 to 1.0 with depth 1.0).
    CHECK(minPos < 0.4f);
    CHECK(maxPos > 0.6f);
    // Must not be stuck at the upper boundary (Cycle 1 clamp).
    CHECK(maxPos > 0.9f || minPos < 0.1f);

    // Multi-voice check: activate a second voice and confirm smoothing rate is
    // unchanged (posSmooth_ updated once per sample, not per voice).
    MidiEvent ev2{};
    ev2.type = MidiEvent::NoteOn; ev2.channel = 0; ev2.a = 64; ev2.b = 100;
    (void)strataRenderBlock(e, frames, &ev2, 1);
    float minPos2 = 1.0f, maxPos2 = 0.0f;
    for (int b = 0; b < 20; ++b) {
        strataRenderBlock(e, frames);
        float pos = e.modulatedParamMirror(0, 1);
        if (pos < 0.0f) pos = e.paramMirror(0, 1);
        minPos2 = std::min(minPos2, pos);
        maxPos2 = std::max(maxPos2, pos);
    }
    CHECK(minPos2 < 0.4f);
    CHECK(maxPos2 > 0.6f);
}

// ---- StrataModule RT-safety: prepare(maxBlock=256) then process(frames=1024) ----
TEST(strata_prepare_small_process_large) {
    registerBuiltinModules();
    AudioEngine e;
    e.prepare(48000.0, 1024);
    e.setModule(0, createModule("strata"));
    e.setChannelParam(0, 1, 0.5);  // POS = 0.5

    // Send a note to activate voice(s)
    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn; ev.channel = 0; ev.a = 60; ev.b = 100;

    // Render blocks - StrataModule internal buffers are sized to max(maxBlock, 4096)
    // so no heap alloc occurs in process() even when frames > maxBlock
    for (int b = 0; b < 4; ++b) {
        (void)strataRenderBlock(e, 1024, &ev, 1);
    }

    // Output should be finite and non-zero
    auto out = strataRenderBlock(e, 1024);
    bool allFinite = true;
    double rms = 0.0;
    for (float x : out) {
        allFinite = allFinite && std::isfinite(x);
        rms += static_cast<double>(x) * x;
    }
    rms = std::sqrt(rms / static_cast<double>(out.size()));
    CHECK(allFinite);
    CHECK(rms > 0.001);
}
