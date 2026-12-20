#include "VizModule.h"

#include <algorithm>
#include <cmath>

namespace expander {

namespace {
constexpr float kTwoPi = 6.28318530717958647692f;

class CymaViz : public VizModule {
public:
    const char* id() const override { return "cyma"; }
    const char* name() const override { return "CYMA"; }
    const char* description() const override { return "LISSAJOUS + CYMATIC ORBIT"; }
    void reset() override { phase_ = 0.0f; lastNote_ = 60; }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i) {
            lastNote_ = notes[i].note;
            phase_ += 0.35f;
        }
    }
    void triggerBurst() override { phase_ += 1.0f; }
    void step(const VizAudioFrame& f, float dt) override {
        phase_ += dt * (0.6f + 2.0f * f.midE + 1.5f * f.highE + 1.0f * f.bands[4] + 0.5f * f.centroid);
        if (f.dominantHz > 0.0f) phase_ += dt * (f.dominantHz / 4000.0f);
    }
    void render(VizCanvas& c) const override {
        const int w = c.width(), h = c.height();
        const int cx = w / 2, cy = h / 2;
        const float ax = static_cast<float>(w) * 0.5f - 4.0f;
        const float ay = static_cast<float>(h) * 0.5f - 3.0f;
        const int lobes = 2 + (lastNote_ % 6);
        const float a = static_cast<float>(lobes);
        const float b = static_cast<float>(lobes + 1);
        for (int k = 0; k < 256; ++k) {
            const float t = static_cast<float>(k) / 256.0f * kTwoPi;
            const int x = cx + static_cast<int>(ax * std::sin(a * t + phase_));
            const int y = cy + static_cast<int>(ay * std::sin(b * t));
            if ((k & 3) == 0) c.px(x, y);
            else c.ditherPx(x, y);
        }
    }

private:
    float phase_ = 0.0f;
    int lastNote_ = 60;
};
}  // namespace

std::unique_ptr<VizModule> makeCymaViz() { return std::unique_ptr<VizModule>(new CymaViz()); }

}  // namespace expander