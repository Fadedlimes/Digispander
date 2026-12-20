#include "test_util.h"

#include <cmath>
#include <string>
#include <vector>

#include "PixelVisualizer.h"
#include "viz/RegisterViz.h"
#include "viz/VizRegistry.h"

using namespace expander;

namespace {

constexpr int kFbW = 480;
constexpr int kFbH = 456;
const VizStageRect kStage{4, 378, 472, 74};

int countInStage(const std::vector<bool>& fb, const VizStageRect& s) {
    int c = 0;
    for (int y = s.y; y < s.y + s.h; ++y)
        for (int x = s.x; x < s.x + s.w; ++x)
            if (fb[static_cast<size_t>(y) * kFbW + x]) ++c;
    return c;
}
int countSet(const std::vector<bool>& fb) {
    int c = 0;
    for (bool b : fb) c += b ? 1 : 0;
    return c;
}
void feed(PixelVisualizer& v, float amp) {
    const double sr = 48000.0;
    StereoFrame blk[256];
    for (int i = 0; i < 256; ++i) {
        const double t = static_cast<double>(i) / sr;
        blk[i].l = static_cast<float>(amp * std::sin(2.0 * 3.14159265 * 440.0 * t));
        blk[i].r = static_cast<float>(amp * std::sin(2.0 * 3.14159265 * 554.0 * t));
    }
    v.pushAudio(blk, 256, sr);
    VizNoteEvent notes[16];
    for (int ch = 0; ch < 16; ++ch) {
        notes[ch].channel = static_cast<uint8_t>(ch);
        notes[ch].note = static_cast<uint8_t>(ch == 0 ? 0 : (ch == 15 ? 127 : 20 + ch * 6));
        notes[ch].velocity = 100;
    }
    v.pushNotes(notes, 16);
}

}  // namespace

TEST(viz_registry_has_all_builtins) {
    registerBuiltInVisualizers();
    auto& reg = VizRegistry::instance();
    CHECK(reg.count() == 12);
    const char* ids[] = {"gol", "dust", "scan", "cyma", "rain", "off",
                         "topo", "turing", "meta", "xor", "hyper", "voronoi"};
    for (const char* id : ids) {
        CHECK(reg.indexOfId(id) >= 0);
        auto m = reg.create(id);
        CHECK(m != nullptr);
        if (m) CHECK(std::string(m->id()) == id);
    }
}

TEST(viz_canvas_strict_clipping) {
    std::vector<bool> fb(static_cast<size_t>(kFbW) * kFbH, false);
    VizCanvas c(fb, kFbW, kFbH, kStage.x, kStage.y, kStage.w, kStage.h);
    c.px(-1, -1);
    c.px(1000, 1000);
    c.px(kStage.w, kStage.h);
    c.rect(-5, -5, 10, 10, true);
    c.line(-100, -100, 1000, 1000);
    c.hline(-50, 0, 1000);
    CHECK(countSet(fb) == countInStage(fb, kStage));
}

TEST(visualizer_all_modes_clip_and_draw) {
    registerBuiltInVisualizers();
    auto& reg = VizRegistry::instance();
    for (int i = 0; i < reg.count(); ++i) {
        const std::string id = reg.entry(i).id;
        if (id == "off") continue;  // 11 active modes
        PixelVisualizer v;
        v.setActiveId(id);
        feed(v, 0.3f);
        v.triggerBurst();
        for (int k = 0; k < 60; ++k) v.step(1.0f / 30.0f);
        std::vector<bool> fb(static_cast<size_t>(kFbW) * kFbH, false);
        v.render(fb, kFbW, kFbH, kStage);
        CHECK(countSet(fb) == countInStage(fb, kStage));
        CHECK(countInStage(fb, kStage) > 0);
        if (id == "hyper") {  // catch x-collapse (all pixels stuck on the left)
            int left = 0, right = 0;
            const int mid = kStage.x + kStage.w / 2;
            for (int y = kStage.y; y < kStage.y + kStage.h; ++y)
                for (int x = kStage.x; x < kStage.x + kStage.w; ++x)
                    if (fb[static_cast<size_t>(y) * kFbW + x]) { if (x < mid) ++left; else ++right; }
            CHECK(left > 0);
            CHECK(right > 0);
        }
        if (id == "turing")  // catch solid-block flooding
            CHECK(countInStage(fb, kStage) < static_cast<int>(0.70 * 472 * 74));
    }
}

TEST(visualizer_silence_loud_reset_no_crash) {
    registerBuiltInVisualizers();
    auto& reg = VizRegistry::instance();
    for (int i = 0; i < reg.count(); ++i) {
        const std::string id = reg.entry(i).id;
        PixelVisualizer v;
        v.setActiveId(id);
        // Silence.
        feed(v, 0.0f);
        for (int k = 0; k < 10; ++k) v.step(1.0f / 30.0f);
        // Loud +/-1.0 peaks.
        feed(v, 1.0f);
        for (int k = 0; k < 10; ++k) v.step(1.0f / 30.0f);
        v.reset();
        std::vector<bool> fb(static_cast<size_t>(kFbW) * kFbH, false);
        v.render(fb, kFbW, kFbH, kStage);
        CHECK(countSet(fb) == countInStage(fb, kStage));
    }
}

TEST(visualizer_random_queue_only_among_queued) {
    PixelVisualizer v;
    v.setQueueIds({"gol", "cyma"});
    v.setAutoCycle(true);
    v.setCycleIntervalSec(10);
    for (int i = 0; i < 11 * 30; ++i) v.step(1.0f / 30.0f);
    CHECK(v.activeId() == "gol" || v.activeId() == "cyma");
    CHECK(v.activeId() != "dust");
    CHECK(v.activeId() != "off");
}

namespace {

void feedSine(PixelVisualizer& v, double freqHz, double amp, double sr, int totalFrames) {
    StereoFrame blk[512];
    double phase = 0.0;
    const double step = 2.0 * 3.14159265358979323846 * freqHz / sr;
    int remaining = totalFrames;
    while (remaining > 0) {
        const int n = std::min(remaining, 512);
        for (int i = 0; i < n; ++i) {
            const float s = static_cast<float>(amp * std::sin(phase));
            blk[static_cast<size_t>(i)].l = s;
            blk[static_cast<size_t>(i)].r = s;
            phase += step;
        }
        v.pushAudio(blk, static_cast<size_t>(n), sr);
        remaining -= n;
    }
}

}  // namespace

TEST(visualizer_80hz_low_band_dominant) {
    PixelVisualizer v;
    feedSine(v, 80.0, 0.5, 48000.0, 1600);
    v.step(1.0f / 30.0f);
    CHECK(v.lowE() > v.midE() * 2.0f);
    CHECK(v.lowE() > v.highE() * 2.0f);
    CHECK(std::fabs(v.dominantHz() - 80.0) < 30.0);
    CHECK(v.bands()[0] + v.bands()[1] > v.bands()[6] + v.bands()[7]);
}

TEST(visualizer_1000hz_mid_band_dominant) {
    PixelVisualizer v;
    feedSine(v, 1000.0, 0.5, 48000.0, 1600);
    v.step(1.0f / 30.0f);
    CHECK(v.midE() > v.lowE() * 2.0f);
    CHECK(v.midE() > v.highE() * 2.0f);
    CHECK(std::fabs(v.dominantHz() - 1000.0) < 60.0);
}

TEST(visualizer_8000hz_high_band_dominant) {
    PixelVisualizer v;
    feedSine(v, 8000.0, 0.5, 48000.0, 1600);
    v.step(1.0f / 30.0f);
    CHECK(v.highE() > v.lowE() * 2.0f);
    CHECK(v.highE() > v.midE() * 2.0f);
    CHECK(std::fabs(v.dominantHz() - 8000.0) < 100.0);
    CHECK(v.bands()[6] + v.bands()[7] > v.bands()[0] + v.bands()[1]);
}

TEST(visualizer_zero_crossing_invariance) {
    PixelVisualizer vA;
    PixelVisualizer vB;
    feedSine(vA, 1000.0, 0.5, 48000.0, 480);   // exactly 10 periods -> ends at zero crossing
    feedSine(vB, 1000.0, 0.5, 48000.0, 492);   // 10.25 periods -> ends near a peak
    vA.step(1.0f / 30.0f);
    vB.step(1.0f / 30.0f);
    CHECK(std::fabs(vA.midE() - vB.midE()) < 0.2f);
    CHECK(std::fabs(vA.dominantHz() - vB.dominantHz()) < 5.0);
}
