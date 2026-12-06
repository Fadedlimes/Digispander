#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kLanes = 16;
constexpr int kDrops = 160;

class RainViz : public VizModule {
public:
    const char* id() const override { return "rain"; }
    const char* name() const override { return "RAIN"; }
    const char* description() const override { return "16-TRACK PIXEL CASCADE"; }
    void reset() override {
        drops_.fill(Drop{0, 0, 0, 0, 0});
        drizzle_ = 0.0f;
    }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i)
            spawn(notes[i].channel, notes[i].note % 8, 0.5f + notes[i].velocity / 127.0f);
    }
    void triggerBurst() override {
        for (int i = 0; i < 12; ++i) spawn(rand(kLanes), rand(8), 1.0f);
    }
    void step(const VizAudioFrame& f, float dt) override {
        const float floorY = static_cast<float>(lh_ - 2);
        for (auto& d : drops_) {
            if (d.life <= 0.0f) continue;
            d.y += d.vy * dt;
            d.vy += 30.0f * dt;
            if (d.y >= floorY) {
                d.y = floorY;
                d.vy = -d.vy * 0.3f;
                d.life -= 2.0f * dt;
                if (d.life <= 0.0f) { d.life = 0.25f; d.vy = -(10.0f + rand01() * 10.0f); }
            }
            d.life -= dt;
        }
        drizzle_ += (f.rmsL + f.rmsR) * 0.5f * dt * 8.0f;
        if (drizzle_ > 1.0f) { drizzle_ = 0.0f; spawn(rand(kLanes), rand(8), 0.6f); }
    }
    void render(VizCanvas& c) const override {
        lw_ = c.width(); lh_ = c.height();
        for (const auto& d : drops_) {
            if (d.life <= 0.0f) continue;
            const int x = static_cast<int>(d.x), y = static_cast<int>(d.y);
            c.px(x, y);
            for (int t = 1; t <= 5; ++t) c.ditherPx(x, y - t);
        }
    }

private:
    int rand(int n) {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<int>((rng_ & 0xFFFFFFu) % static_cast<uint32_t>(n ? n : 1));
    }
    float rand01() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<float>(rng_ & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }
    void spawn(int lane, int subX, float speed) {
        lane = ((lane % kLanes) + kLanes) % kLanes;
        const float laneW = static_cast<float>(lw_) / kLanes;
        for (auto& d : drops_) {
            if (d.life > 0.0f) continue;
            d.lane = lane;
            d.x = lane * laneW + static_cast<float>(subX) / 8.0f * laneW;
            d.y = 0.0f;
            d.vy = 20.0f + speed * 40.0f;
            d.life = 3.0f;
            return;
        }
    }
    struct Drop { float x, y, vy, life; int lane; };
    std::array<Drop, kDrops> drops_{};
    mutable int lw_ = 472, lh_ = 74;
    float drizzle_ = 0.0f;
    uint32_t rng_ = 0xabcdef01u;
};
}  // namespace

std::unique_ptr<VizModule> makeRainViz() { return std::unique_ptr<VizModule>(new RainViz()); }

}  // namespace expander