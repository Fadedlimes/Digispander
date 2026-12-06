#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kScanL = 10;
constexpr int kScanCols = 160;

class ScanViz : public VizModule {
public:
    const char* id() const override { return "scan"; }
    const char* name() const override { return "SCAN"; }
    const char* description() const override { return "RUTT-ETRA 3D SCANLINES"; }
    void reset() override {
        for (auto& r : scan_) r.fill(0.0f);
        ripple_.fill(0.0f);
        head_ = 0;
    }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i) {
            const int col = static_cast<int>(notes[i].note / 127.0f * (kScanCols - 1));
            for (int d = -6; d <= 6; ++d) {
                const int cc = col + d;
                if (cc >= 0 && cc < kScanCols)
                    ripple_[static_cast<size_t>(cc)] += 0.9f * std::exp(-static_cast<float>(d * d) / 8.0f);
            }
        }
    }
    void triggerBurst() override {
        const int col = kScanCols / 2;
        for (int d = -8; d <= 8; ++d) {
            const int cc = col + d;
            if (cc >= 0 && cc < kScanCols)
                ripple_[static_cast<size_t>(cc)] += 1.0f * std::exp(-static_cast<float>(d * d) / 10.0f);
        }
    }
    void step(const VizAudioFrame& f, float dt) override {
        (void)dt;
        head_ = (head_ + 1) % kScanL;
        const int start = static_cast<int>(f.historyHead) - kScanCols * 3;
        const double sr = f.sampleRate > 0.0 ? f.sampleRate : 48000.0;
        (void)sr;
        for (int c = 0; c < kScanCols; ++c) {
            float v = 0.0f;
            if (f.history != nullptr && f.historyCount > 0) {
                const int idx = (start + c * 3) & 1023;
                const StereoFrame fr = f.history[static_cast<size_t>(idx)];
                v = 0.5f * (fr.l + fr.r) * 3.0f;
            }
            float disp = std::tanh(v) * 15.0f;
            disp += ripple_[static_cast<size_t>(c)];
            disp = std::clamp(disp, 0.0f, 20.0f);
            scan_[static_cast<size_t>(head_)][static_cast<size_t>(c)] = disp;
            ripple_[static_cast<size_t>(c)] *= 0.88f;
        }
    }
    void render(VizCanvas& c) const override {
        const int w = c.width(), h = c.height();
        std::array<int, kScanCols> horizon;
        horizon.fill(h);
        const float bottom = static_cast<float>(h - 4);
        const float top = 18.0f;
        const float spacing = (kScanL > 1) ? (bottom - top) / static_cast<float>(kScanL - 1) : 0.0f;
        for (int i = 0; i < kScanL; ++i) {
            const float baseY = bottom - static_cast<float>(i) * spacing;
            const int row = (head_ - i + kScanL) % kScanL;
            int prevY = -1;
            for (int col = 0; col < kScanCols && col * 3 < w; ++col) {
                const int x = col * 3;
                int y = static_cast<int>(baseY - scan_[static_cast<size_t>(row)][static_cast<size_t>(col)]);
                y = std::clamp(y, 1, h - 2);
                int& hz = horizon[static_cast<size_t>(col)];
                if (y < hz) {
                    for (int yy = y + 1; yy < hz; ++yy) c.px(x, yy, false);
                    if (prevY >= 0) {
                        const int a = std::min(prevY, y), b = std::max(prevY, y);
                        for (int yy = a; yy <= b; ++yy)
                            if (yy < hz) c.px(x, yy);
                    }
                    c.px(x, y);
                    c.ditherPx(x, y + 1);
                    hz = y;
                }
                prevY = y;
            }
        }
    }

private:
    std::array<std::array<float, kScanCols>, kScanL> scan_{};
    std::array<float, kScanCols> ripple_{};
    int head_ = 0;
};
}  // namespace

std::unique_ptr<VizModule> makeScanViz() { return std::unique_ptr<VizModule>(new ScanViz()); }

}  // namespace expander