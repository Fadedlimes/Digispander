#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kEmitters = 5;

class XorViz : public VizModule {
public:
    const char* id() const override { return "xor"; }
    const char* name() const override { return "XOR"; }
    const char* description() const override { return "BOOLEAN XOR INTERFERENCE RINGS"; }
    void reset() override {
        for (int i = 0; i < kEmitters; ++i)
            e_[i] = Emitter{rand01() * 472.0f, rand01() * 74.0f, rand01() * 6.28f, i};
    }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i) e_[notes[i].note % kEmitters].phase += 1.0f;
    }
    void triggerBurst() override { for (auto& e : e_) e.phase += 2.0f; }
    void step(const VizAudioFrame& f, float dt) override {
        spacing_ = 6.0f + f.lowE * 8.0f;
        for (auto& e : e_) {
            e.x += std::cos(e.phase) * (4.0f + f.midE * 10.0f) * dt;
            e.y += std::sin(e.phase) * (4.0f + f.midE * 10.0f) * dt;
            e.phase += dt * (0.5f + f.midE * 2.0f);
            if (e.x < 0) e.x = 0;
            if (e.x > 472) e.x = 472;
            if (e.y < 0) e.y = 0;
            if (e.y > 74) e.y = 74;
            if (f.transient > 0.1f) e.phase += 1.0f;
        }
    }
    void render(VizCanvas& c) const override {
        const int w = c.width(), h = c.height();
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int cnt = 0;
                for (const auto& e : e_) {
                    const float dx = x - e.x, dy = y - e.y;
                    const float d = std::sqrt(dx * dx + dy * dy);
                    float m = std::fmod(d - e.phase, spacing_);
                    if (m < 0) m += spacing_;
                    if (m < 1.6f) ++cnt;
                }
                if (cnt & 1) c.px(x, y);
            }
        }
    }

private:
    float rand01() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<float>(rng_ & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }
    struct Emitter { float x, y, phase; int id; };
    std::array<Emitter, kEmitters> e_{};
    float spacing_ = 8.0f;
    uint32_t rng_ = 0x77778888u;
};
}  // namespace

std::unique_ptr<VizModule> makeXorViz() { return std::unique_ptr<VizModule>(new XorViz()); }

}  // namespace expander