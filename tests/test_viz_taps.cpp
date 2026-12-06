#include "test_util.h"

#include <cmath>
#include <vector>

#include "AudioEngine.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"

using namespace expander;

namespace {

struct RenderScratch {
    std::vector<float> in;
    std::vector<float*> ptrs;
    std::vector<float> oL, oR, uL, uR;

    explicit RenderScratch(int frames, int ptrCount = 32)
        : in(static_cast<size_t>(frames) * ptrCount, 0.0f),
          ptrs(static_cast<size_t>(ptrCount), nullptr),
          oL(static_cast<size_t>(frames), 0.0f),
          oR(static_cast<size_t>(frames), 0.0f),
          uL(static_cast<size_t>(frames), 0.0f),
          uR(static_cast<size_t>(frames), 0.0f) {
        for (int i = 0; i < ptrCount; ++i)
            ptrs[static_cast<size_t>(i)] = in.data() + static_cast<size_t>(i) * frames;
    }

    void render(AudioEngine& e, const MidiEvent* ev, int nEv, int frames) {
        e.render(ptrs.data(), ev, nEv, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    }
};

}  // namespace

TEST(viz_note_event_captured) {
    registerBuiltinModules();
    AudioEngine e;
    e.prepare(48000.0, 256);
    e.setModule(0, createModule("tb303"));

    const int frames = 256;
    RenderScratch s(frames);
    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn;
    ev.channel = 0;
    ev.a = 60;
    ev.b = 77;
    s.render(e, &ev, 1, frames);

    VizNoteEvent notes[8];
    const size_t n = e.popVizNotes(notes, 8);
    CHECK(n == 1);
    if (n == 1) {
        CHECK(notes[0].channel == 0);
        CHECK(notes[0].note == 60);
        CHECK(notes[0].velocity == 77);
    }
    // Note-off (velocity 0) must not be captured.
    MidiEvent off{};
    off.type = MidiEvent::NoteOff;
    off.channel = 0;
    off.a = 60;
    off.b = 0;
    s.render(e, &off, 1, frames);
    CHECK(e.popVizNotes(notes, 8) == 0);
}

TEST(viz_audio_matches_rendered_output) {
    registerBuiltinModules();
    AudioEngine e;
    e.prepare(48000.0, 256);
    e.setModule(0, createModule("tb303"));

    const int frames = 256;
    RenderScratch s(frames);
    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn;
    ev.channel = 0;
    ev.a = 45;
    ev.b = 100;
    s.render(e, &ev, 1, frames);

    StereoFrame viz[512];
    const size_t n = e.popVizAudio(viz, 512);
    CHECK(n == static_cast<size_t>(frames));
    for (int i = 0; i < frames && i < static_cast<int>(n); ++i) {
        CHECK(viz[i].l == s.oL[static_cast<size_t>(i)]);
        CHECK(viz[i].r == s.oR[static_cast<size_t>(i)]);
    }
}

TEST(recording_captures_samples_exactly) {
    registerBuiltinModules();
    AudioEngine e;
    e.prepare(48000.0, 256);
    e.setModule(0, createModule("tb303"));

    const int frames = 256;
    const int blocks = 3;
    RenderScratch s(frames);
    MidiEvent ev{};
    ev.type = MidiEvent::NoteOn;
    ev.channel = 0;
    ev.a = 57;
    ev.b = 90;

    std::vector<StereoFrame> expected;
    expected.reserve(static_cast<size_t>(frames) * blocks);

    e.setRecordingActive(true);
    CHECK(e.isRecordingActive());
    for (int b = 0; b < blocks; ++b) {
        s.render(e, &ev, 1, frames);
        for (int i = 0; i < frames; ++i)
            expected.push_back(StereoFrame{s.oL[static_cast<size_t>(i)], s.oR[static_cast<size_t>(i)]});
    }

    const uint64_t total = static_cast<uint64_t>(frames) * blocks;
    CHECK(e.recordedFrames() == total);
    CHECK(e.droppedRecordFrames() == 0);

    std::vector<StereoFrame> got(expected.size());
    const size_t n = e.popRecordedFrames(got.data(), got.size());
    CHECK(n == expected.size());
    for (size_t i = 0; i < n; ++i) {
        CHECK(got[i].l == expected[i].l);
        CHECK(got[i].r == expected[i].r);
    }

    e.setRecordingActive(false);
    CHECK(!e.isRecordingActive());
}

TEST(recording_overflow_drops_without_blocking) {
    AudioEngine e;
    const int frames = 512;
    e.prepare(48000.0, frames);

    const int blocks = 600;  // 307200 frames > 262144 ring capacity
    RenderScratch s(frames);

    e.setRecordingActive(true);
    for (int b = 0; b < blocks; ++b) s.render(e, nullptr, 0, frames);

    const uint64_t rec = e.recordedFrames();
    const uint64_t drop = e.droppedRecordFrames();
    const uint64_t total = static_cast<uint64_t>(frames) * blocks;
    CHECK(rec + drop == total);  // every rendered frame is pushed or dropped
    CHECK(drop > 0);
    CHECK(rec <= 262144);
    e.setRecordingActive(false);
}

TEST(recording_inactive_captures_nothing) {
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    RenderScratch s(frames);
    s.render(e, nullptr, 0, frames);
    CHECK(e.recordedFrames() == 0);
    CHECK(e.droppedRecordFrames() == 0);
    StereoFrame tmp[4];
    CHECK(e.popRecordedFrames(tmp, 4) == 0);
}