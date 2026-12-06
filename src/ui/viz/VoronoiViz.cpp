#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kSeeds = 16;
constexpr int kSW = 472;
constexpr int kSH = 74;

class VoronoiViz : public VizModule {
public:
    const char* id() const override { return "voronoi"; }
    const char* name() const override { return "VORO"; }
    const char* description() const override { return "VORONOI FRACTURE MESH"; }
    void reset() override {
        for (int i = 0; i < kSeeds; ++i)
            s_[i] = Seed{rand01() * kSW, rand01() * kSH, (rand01() - 0.5f) * 8.0f, (rand01() - 0.5f) * 8.0f};
        flash_ = 0;
    }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i) {
            auto& s = s_[notes[i].note % kSeeds];
            s.vx += (rand01() - 0.5f) * 12.0f;
            s.vy += (rand01() - 0.5f) * 12.0f;
        }
        flash_ = 1;
    }
    void triggerBurst() override { flash_ = 1; for (auto& s : s_) { s.vx += (rand01() - 0.5f) * 16; s.vy += (rand01() - 0.5f) * 16; } }
    void step(const VizAudioFrame& f, float dt) override {
        const float sp = 0.5f + f.rmsL + f.rmsR;
        for (auto& s : s_) {
            s.x += s.vx * dt * sp;
            s.y += s.vy * dt * sp;
            if (s.x < 0) { s.x = 0; s.vx = std::fabs(s.vx); }
            if (s.x > kSW) { s.x = kSW; s.vx = -std::fabs(s.vx); }
            if (s.y < 0) { s.y = 0; s.vy = std::fabs(s.vy); }
            if (s.y > kSH) { s.y = kSH; s.vy = -std::fabs(s.vy); }
        }
        if (f.transient > 0.1f || f.lowE > 0.2f) flash_ = 1;
        flash_ *= 0.9f;
    }
    void render(VizCanvas& c) const override {
        const int w = std::min(kSW, c.width()), h = std::min(kSH, c.height());
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int best = 0;
                float bd = 1e30f;
                for (int i = 0; i < kSeeds; ++i) {
                    const float dx = x - s_[i].x, dy = y - s_[i].y;
                    const float d = dx * dx + dy * dy;
                    if (d < bd) { bd = d; best = i; }
                }
                map_[static_cast<size_t>(y) * kSW + static_cast<size_t>(x)] = static_cast<uint8_t>(best);
            }
        }
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const uint8_t id = map_[static_cast<size_t>(y) * kSW + static_cast<size_t>(x)];
                bool border = false;
                if (x + 1 < w && map_[static_cast<size_t>(y) * kSW + static_cast<size_t>(x + 1)] != id) border = true;
                if (y + 1 < h && map_[static_cast<size_t>(y + 1) * kSW + static_cast<size_t>(x)] != id) border = true;
                if (border) c.px(x, y);
                else if (flash_ > 0.3f && (id % 3 == 0)) c.ditherPx(x, y);
            }
        }
    }

private:
    float rand01() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<float>(rng_ & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }
    struct Seed { float x, y, vx, vy; };
    std::array<Seed, kSeeds> s_{};
    mutable std::array<uint8_t, kSW * kSH> map_{};
    float flash_ = 0.0f;
    uint32_t rng_ = 0x99990000u;
};
}  // namespace

std::unique_ptr<VizModule> makeVoronoiViz() { return std::unique_ptr<VizModule>(new VoronoiViz()); }

}  // namespace expander