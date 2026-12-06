#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kDustN = 256;

class DustViz : public VizModule {
public:
    const char* id() const override { return "dust"; }
    const char* name() const override { return "DUST"; }
    const char* description() const override { return "PARTICLE FLock - NOTES+BASS"; }
    void reset() override { dust_.fill(Particle{0, 0, 0, 0, 0, 0, 0}); }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i) {
            const float xNorm = notes[i].note / 127.0f;
            const int n = 6 + static_cast<int>((notes[i].velocity / 127.0f) * 6.0f);
            erupt(xNorm, n, 0.6f + notes[i].velocity / 127.0f);
        }
    }
    void triggerBurst() override { erupt(0.5f, 14, 1.2f); }
    void step(const VizAudioFrame& f, float dt) override {
        const float floorY = static_cast<float>(lh_ - 2);
        const float gust = f.lowE * 30.0f + f.transient * 60.0f;
        for (auto& p : dust_) {
            if (p.life <= 0.0f) continue;
            p.px = p.x; p.py = p.y;
            p.vy += 60.0f * dt - gust * dt;
            p.vx += (rand01() - 0.5f) * f.highE * 80.0f * dt;
            p.x += p.vx * dt; p.y += p.vy * dt;
            if (p.y >= floorY) { p.y = floorY; p.vy *= -0.45f; p.vx *= 0.7f; }
            if (p.x < 0.0f) { p.x = 0.0f; p.vx = std::fabs(p.vx); }
            if (p.x > static_cast<float>(lw_ - 1)) { p.x = static_cast<float>(lw_ - 1); p.vx = -std::fabs(p.vx); }
            p.life -= dt;
        }
    }
    void render(VizCanvas& c) const override {
        lw_ = c.width(); lh_ = c.height();
        for (const auto& p : dust_) {
            if (p.life <= 0.0f) continue;
            c.px(static_cast<int>(p.x), static_cast<int>(p.y));
            c.ditherPx(static_cast<int>(p.px), static_cast<int>(p.py));
        }
    }

private:
    float rand01() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<float>(rng_ & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }
    void erupt(float xNorm, int count, float power) {
        xNorm = std::clamp(xNorm, 0.0f, 1.0f);
        const float baseX = xNorm * static_cast<float>(lw_ - 1);
        const float floorY = static_cast<float>(lh_ - 2);
        int spawned = 0;
        for (auto& p : dust_) {
            if (p.life > 0.0f) continue;
            p.x = baseX + (rand01() - 0.5f) * 10.0f;
            p.y = floorY; p.px = p.x; p.py = p.y;
            p.vx = (rand01() - 0.5f) * 40.0f * power;
            p.vy = -(30.0f + rand01() * 50.0f) * power;
            p.life = 1.0f + rand01() * 1.5f;
            if (++spawned >= count) break;
        }
    }
    struct Particle { float x, y, px, py, vx, vy, life; };
    std::array<Particle, kDustN> dust_{};
    mutable int lw_ = 472, lh_ = 74;
    uint32_t rng_ = 0x87654321u;
};
}  // namespace

std::unique_ptr<VizModule> makeDustViz() { return std::unique_ptr<VizModule>(new DustViz()); }

}  // namespace expander