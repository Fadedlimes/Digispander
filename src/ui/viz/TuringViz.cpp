#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kGW = 236;
constexpr int kGH = 37;
constexpr int kCell = 2;
constexpr int kTotal = kGW * kGH;

class TuringViz : public VizModule {
public:
    const char* id() const override { return "turing"; }
    const char* name() const override { return "TURING"; }
    const char* description() const override { return "GRAY-SCOTT REACTION-DIFFUSION"; }
    void reset() override {
        a_.fill(1.0f);
        b_.fill(0.0f);
        for (int i = 0; i < 12; ++i)
            seed(static_cast<float>(i) / 12.0f + 0.02f, 0.2f + 0.6f * rand01(), 2.0f + rand01() * 2.0f);
        // Warm up so coral is already formed on first display.
        for (int i = 0; i < 120; ++i) iterate(0.037f, 0.060f);
    }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i)
            seed(notes[i].note / 127.0f, notes[i].channel / 16.0f, 2.0f);
    }
    void triggerBurst() override { seed(rand01(), rand01(), 3.0f); }
    void step(const VizAudioFrame& f, float dt) override {
        (void)dt;
        const float feed = std::clamp(0.036f + f.lowE * 0.008f, 0.030f, 0.044f);
        const float kill = std::clamp(0.060f + f.highE * 0.003f - f.transient * 0.002f, 0.057f, 0.064f);
        for (int s = 0; s < 4; ++s) iterate(feed, kill);
        // Anti-flood: keep coral coverage in a sane band.
        int active = 0;
        for (int i = 0; i < kTotal; ++i) if (b_[static_cast<size_t>(i)] > 0.25f) ++active;
        const float frac = static_cast<float>(active) / kTotal;
        if (frac > 0.65f || frac < 0.02f) {
            a_.fill(1.0f);
            b_.fill(0.0f);
            for (int i = 0; i < 12; ++i)
                seed(static_cast<float>(i) / 12.0f + 0.02f, 0.2f + 0.6f * rand01(), 2.0f + rand01() * 2.0f);
            for (int i = 0; i < 40; ++i) iterate(0.037f, 0.062f);
        }
        if (f.transient > 0.2f) seed(rand01(), rand01(), 2.0f);
    }
    void render(VizCanvas& c) const override {
        for (int y = 0; y < kGH; ++y)
            for (int x = 0; x < kGW; ++x)
                if (b_[static_cast<size_t>(y * kGW + x)] > 0.25f)
                    c.rect(x * kCell, y * kCell, kCell, kCell, true);
    }

private:
    void iterate(float feed, float kill) {
        for (int y = 0; y < kGH; ++y) {
            for (int x = 0; x < kGW; ++x) {
                const int i = y * kGW + x;
                const float l = a_[static_cast<size_t>(y * kGW + (x + kGW - 1) % kGW)];
                const float r = a_[static_cast<size_t>(y * kGW + (x + 1) % kGW)];
                const float u = a_[static_cast<size_t>(((y + kGH - 1) % kGH) * kGW + x)];
                const float d = a_[static_cast<size_t>(((y + 1) % kGH) * kGW + x)];
                const float lap = (l + r + u + d) - 4.0f * a_[static_cast<size_t>(i)];
                const float bl = b_[static_cast<size_t>(y * kGW + (x + kGW - 1) % kGW)];
                const float br = b_[static_cast<size_t>(y * kGW + (x + 1) % kGW)];
                const float bu = b_[static_cast<size_t>(((y + kGH - 1) % kGH) * kGW + x)];
                const float bd = b_[static_cast<size_t>(((y + 1) % kGH) * kGW + x)];
                const float lapB = (bl + br + bu + bd) - 4.0f * b_[static_cast<size_t>(i)];
                const float av = a_[static_cast<size_t>(i)];
                const float bv = b_[static_cast<size_t>(i)];
                const float reaction = av * bv * bv;
                na_[static_cast<size_t>(i)] = std::clamp(av + (0.16f * lap - reaction + feed * (1.0f - av)), 0.0f, 1.0f);
                nb_[static_cast<size_t>(i)] = std::clamp(bv + (0.08f * lapB + reaction - (kill + feed) * bv), 0.0f, 1.0f);
            }
        }
        a_ = na_;
        b_ = nb_;
    }
    float rand01() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<float>(rng_ & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }
    void seed(float nx, float ny, float rad) {
        const int cx = static_cast<int>(nx * kGW), cy = static_cast<int>(ny * kGH);
        const int rr = static_cast<int>(rad);
        for (int dy = -rr; dy <= rr; ++dy)
            for (int dx = -rr; dx <= rr; ++dx) {
                if (dx * dx + dy * dy > rr * rr) continue;
                const int x = (cx + dx + kGW) % kGW, y = (cy + dy + kGH) % kGH;
                b_[static_cast<size_t>(y * kGW + x)] = 1.0f;
                a_[static_cast<size_t>(y * kGW + x)] = 0.0f;
            }
    }
    std::array<float, kTotal> a_{}, b_{}, na_{}, nb_{};
    uint32_t rng_ = 0x33334444u;
};
}  // namespace

std::unique_ptr<VizModule> makeTuringViz() { return std::unique_ptr<VizModule>(new TuringViz()); }

}  // namespace expander