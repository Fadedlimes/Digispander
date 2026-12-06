#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kGW = 118;
constexpr int kGH = 19;
constexpr int kCell = 4;

class TopoViz : public VizModule {
public:
    const char* id() const override { return "topo"; }
    const char* name() const override { return "TOPO"; }
    const char* description() const override { return "ISOLINE TOPOGRAPHIC MAP"; }
    void reset() override {
        phase_ = 0.0f;
        peaks_.fill(Peak{0, 0, 0});
        numPeaks_ = 0;
    }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i) {
            if (numPeaks_ >= 8) break;
            peaks_[numPeaks_++] = Peak{static_cast<float>(notes[i].note) / 127.0f * kGW,
                                       static_cast<float>(notes[i].channel) / 16.0f * kGH, 1.0f};
        }
    }
    void triggerBurst() override {
        for (int i = 0; i < 4 && numPeaks_ < 8; ++i)
            peaks_[numPeaks_++] = Peak{rand01() * kGW, rand01() * kGH, 1.0f};
    }
    void step(const VizAudioFrame& f, float dt) override {
        phase_ += dt * (0.3f + f.midE * 2.0f + f.highE * 2.0f);
        f_low_ = f.lowE;
        f_mid_ = f.midE;
        f_high_ = f.highE;
        for (int i = 0; i < numPeaks_; ++i) peaks_[i].amp *= 0.99f;
    }
    void render(VizCanvas& c) const override {
        const float thr[5] = {0.25f, 0.42f, 0.58f, 0.74f, 0.88f};
        for (int gy = 0; gy < kGH - 1; ++gy) {
            for (int gx = 0; gx < kGW - 1; ++gx) {
                const float h00 = field(gx, gy);
                const float h10 = field(gx + 1, gy);
                const float h11 = field(gx + 1, gy + 1);
                const float h01 = field(gx, gy + 1);
                for (int t = 0; t < 5; ++t) {
                    const float th = thr[t];
                    float cx[4], cy[4];
                    int n = 0;
                    if ((h00 > th) != (h10 > th)) { cross(gx, gy, gx + 1, gy, h00, h10, th, cx[n], cy[n]); ++n; }
                    if ((h10 > th) != (h11 > th)) { cross(gx + 1, gy, gx + 1, gy + 1, h10, h11, th, cx[n], cy[n]); ++n; }
                    if ((h11 > th) != (h01 > th)) { cross(gx + 1, gy + 1, gx, gy + 1, h11, h01, th, cx[n], cy[n]); ++n; }
                    if ((h01 > th) != (h00 > th)) { cross(gx, gy + 1, gx, gy, h01, h00, th, cx[n], cy[n]); ++n; }
                    if (n == 2) c.line(static_cast<int>(cx[0]), static_cast<int>(cy[0]),
                                       static_cast<int>(cx[1]), static_cast<int>(cy[1]));
                    else if (n == 4) {
                        c.line(static_cast<int>(cx[0]), static_cast<int>(cy[0]), static_cast<int>(cx[1]), static_cast<int>(cy[1]));
                        c.line(static_cast<int>(cx[2]), static_cast<int>(cy[2]), static_cast<int>(cx[3]), static_cast<int>(cy[3]));
                    }
                }
            }
        }
    }

private:
    float field(int gx, int gy) const {
        float h = 0.0f;
        for (int p = 0; p < numPeaks_; ++p) {
            const float dx = gx - peaks_[p].x + 2.0f * std::sin(phase_ + p);
            const float dy = gy - peaks_[p].y + 2.0f * std::cos(phase_ * 1.3f + p);
            h += peaks_[p].amp * std::exp(-(dx * dx + dy * dy) / 40.0f);
        }
        h += 0.15f * std::sin(gx * 0.3f + phase_) * std::cos(gy * 0.4f - phase_);
        return h * (1.0f + 2.0f * (f_low_ + f_mid_ + f_high_));
    }
    static void cross(float x0, float y0, float x1, float y1, float v0, float v1, float th,
                      float& ox, float& oy) {
        const float t = (th - v0) / (v1 - v0);
        ox = (x0 + (x1 - x0) * t) * kCell;
        oy = (y0 + (y1 - y0) * t) * kCell;
    }
    float rand01() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<float>(rng_ & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }
    struct Peak { float x, y, amp; };
    std::array<Peak, 8> peaks_{};
    int numPeaks_ = 0;
    float phase_ = 0.0f;
    float f_low_ = 0.0f, f_mid_ = 0.0f, f_high_ = 0.0f;
    uint32_t rng_ = 0x11112222u;
};
}  // namespace

std::unique_ptr<VizModule> makeTopoViz() { return std::unique_ptr<VizModule>(new TopoViz()); }

}  // namespace expander