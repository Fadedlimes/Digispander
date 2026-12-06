#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kGW = 236;
constexpr int kGH = 37;
constexpr int kCell = 2;
constexpr int kBalls = 7;

class MetaViz : public VizModule {
public:
    const char* id() const override { return "meta"; }
    const char* name() const override { return "META"; }
    const char* description() const override { return "MARCHING SQUARES METABALLS"; }
    void reset() override {
        for (int i = 0; i < kBalls; ++i)
            balls_[i] = Ball{20.0f + rand01() * (kGW - 40.0f), 7.0f + rand01() * (kGH - 14.0f),
                             (rand01() - 0.5f) * 16.0f, (rand01() - 0.5f) * 16.0f,
                             7.0f + rand01() * 5.0f};
    }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i) {
            auto& b = balls_[notes[i].note % kBalls];
            b.vx += (rand01() - 0.5f) * 24.0f;
            b.vy += (rand01() - 0.5f) * 24.0f;
        }
    }
    void triggerBurst() override {
        for (auto& b : balls_) { b.vx += (rand01() - 0.5f) * 32.0f; b.vy += (rand01() - 0.5f) * 32.0f; }
    }
    void step(const VizAudioFrame& f, float dt) override {
        scale_ = 0.8f + 0.9f * (f.lowE + f.midE + f.highE + 0.5f * (f.rmsL + f.rmsR));
        for (auto& b : balls_) {
            b.x += b.vx * dt;
            b.y += b.vy * dt;
            if (b.x < 20.0f) { b.x = 20.0f; b.vx = std::fabs(b.vx); }
            if (b.x > kGW - 20.0f) { b.x = kGW - 20.0f; b.vx = -std::fabs(b.vx); }
            if (b.y < 7.0f) { b.y = 7.0f; b.vy = std::fabs(b.vy); }
            if (b.y > kGH - 7.0f) { b.y = kGH - 7.0f; b.vy = -std::fabs(b.vy); }
            if (f.transient > 0.1f) { b.vx += (rand01() - 0.5f) * 16.0f; b.vy += (rand01() - 0.5f) * 16.0f; }
        }
    }
    void render(VizCanvas& c) const override {
        for (int gy = 0; gy < kGH - 1; ++gy) {
            for (int gx = 0; gx < kGW - 1; ++gx) {
                const float h00 = field(gx, gy);
                const float h10 = field(gx + 1, gy);
                const float h11 = field(gx + 1, gy + 1);
                const float h01 = field(gx, gy + 1);
                float cx[4], cy[4];
                int n = 0;
                if ((h00 > 1.0f) != (h10 > 1.0f)) { cross(gx, gy, gx + 1, gy, h00, h10, cx[n], cy[n]); ++n; }
                if ((h10 > 1.0f) != (h11 > 1.0f)) { cross(gx + 1, gy, gx + 1, gy + 1, h10, h11, cx[n], cy[n]); ++n; }
                if ((h11 > 1.0f) != (h01 > 1.0f)) { cross(gx + 1, gy + 1, gx, gy + 1, h11, h01, cx[n], cy[n]); ++n; }
                if ((h01 > 1.0f) != (h00 > 1.0f)) { cross(gx, gy + 1, gx, gy, h01, h00, cx[n], cy[n]); ++n; }
                if (n == 2)
                    c.line(static_cast<int>(cx[0]), static_cast<int>(cy[0]), static_cast<int>(cx[1]), static_cast<int>(cy[1]));
                else if (n == 4) {
                    c.line(static_cast<int>(cx[0]), static_cast<int>(cy[0]), static_cast<int>(cx[1]), static_cast<int>(cy[1]));
                    c.line(static_cast<int>(cx[2]), static_cast<int>(cy[2]), static_cast<int>(cx[3]), static_cast<int>(cy[3]));
                }
            }
        }
    }

private:
    float field(int gx, int gy) const {
        float sum = 0.0f;
        for (const auto& b : balls_) {
            const float dx = gx - b.x, dy = gy - b.y;
            const float r = b.r * scale_;
            sum += (r * r) / (dx * dx + dy * dy + 1.0f);
        }
        return sum;
    }
    static void cross(float x0, float y0, float x1, float y1, float v0, float v1, float& ox, float& oy) {
        const float t = (1.0f - v0) / (v1 - v0);
        ox = (x0 + (x1 - x0) * t) * kCell;
        oy = (y0 + (y1 - y0) * t) * kCell;
    }
    float rand01() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<float>(rng_ & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }
    struct Ball { float x, y, vx, vy, r; };
    std::array<Ball, kBalls> balls_{};
    float scale_ = 1.0f;
    uint32_t rng_ = 0x55556666u;
};
}  // namespace

std::unique_ptr<VizModule> makeMetaViz() { return std::unique_ptr<VizModule>(new MetaViz()); }

}  // namespace expander