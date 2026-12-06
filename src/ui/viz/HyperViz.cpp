#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace expander {

namespace {
constexpr int kVerts = 16;
constexpr int kOctV = 6;

class HyperViz : public VizModule {
public:
    const char* id() const override { return "hyper"; }
    const char* name() const override { return "HYPER"; }
    const char* description() const override { return "4D TESSERACT WIREFRAME"; }
    void reset() override { ax_ = 0.6f; ay_ = 0.3f; az_ = 0.0f; pulse_ = 0.0f; }
    void onNotes(const VizNoteEvent*, size_t) override { pulse_ = 1.0f; }
    void triggerBurst() override { pulse_ = 1.5f; }
    void step(const VizAudioFrame& f, float dt) override {
        const float stereo = std::fabs(f.rmsL - f.rmsR);
        ax_ += dt * (0.4f + f.midE * 2.0f);
        ay_ += dt * (0.3f + f.highE * 2.0f + stereo * 2.0f);
        az_ += dt * (0.2f + f.midE);
        pulse_ *= 0.9f;
        if (f.transient > 0.1f) pulse_ = 1.0f;
        rmsL_ = f.rmsL;
        rmsR_ = f.rmsR;
    }
    void render(VizCanvas& c) const override {
        const int w = c.width(), h = c.height();
        const float cx = w * 0.5f, cy = h * 0.5f;
        const float maxR = 26.0f;
        float px_[kVerts], py_[kVerts];
        float maxAbs = 0.0001f;
        for (int i = 0; i < kVerts; ++i) {
            float v[4] = {(i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f,
                          (i & 4) ? 1.0f : -1.0f, (i & 8) ? 1.0f : -1.0f};
            rot(v[0], v[3], ax_);
            rot(v[1], v[3], ay_);
            rot(v[2], v[3], az_);
            const float w4 = 3.2f / (3.2f - v[3]);
            v[0] *= w4; v[1] *= w4; v[2] *= w4;
            maxAbs = std::max(maxAbs, std::max(std::fabs(v[0]), std::fabs(v[1])));
        }
        const float sc = (maxR * (1.0f + 0.25f * pulse_)) / maxAbs;
        for (int i = 0; i < kVerts; ++i) {
            float v[4] = {(i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f,
                          (i & 4) ? 1.0f : -1.0f, (i & 8) ? 1.0f : -1.0f};
            rot(v[0], v[3], ax_);
            rot(v[1], v[3], ay_);
            rot(v[2], v[3], az_);
            const float w4 = 3.2f / (3.2f - v[3]);
            px_[i] = cx + v[0] * w4 * sc;
            py_[i] = cy + v[1] * w4 * sc;
        }
        for (int i = 0; i < kVerts; ++i)
            for (int b = 0; b < 4; ++b) {
                const int j = i ^ (1 << b);
                if (j > i) edge(c, px_[i], py_[i], px_[j], py_[j]);
            }
        // Stereo octahedra.
        drawOcta(c, w * 0.20f, cy, 8.0f * (1.0f + 0.6f * rmsL_), ax_ * 1.3f, ay_);
        drawOcta(c, w * 0.80f, cy, 8.0f * (1.0f + 0.6f * rmsR_), -ax_ * 1.1f, ay_ * 0.8f);
    }

private:
    static void rot(float& a, float& b, float ang) {
        const float c = std::cos(ang), s = std::sin(ang);
        const float na = a * c - b * s, nb = a * s + b * c;
        a = na; b = nb;
    }
    static void edge(VizCanvas& c, float x0, float y0, float x1, float y1) {
        const int w = c.width(), h = c.height();
        const int xi0 = static_cast<int>(std::clamp(x0, 2.0f, static_cast<float>(w - 3)));
        const int yi0 = static_cast<int>(std::clamp(y0, 4.0f, static_cast<float>(h - 5)));
        const int xi1 = static_cast<int>(std::clamp(x1, 2.0f, static_cast<float>(w - 3)));
        const int yi1 = static_cast<int>(std::clamp(y1, 4.0f, static_cast<float>(h - 5)));
        c.line(xi0, yi0, xi1, yi1);
    }
    void drawOcta(VizCanvas& c, float cx, float cy, float rad, float ax, float ay) const {
        float px_[kOctV], py_[kOctV];
        const float base[kOctV][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        for (int i = 0; i < kOctV; ++i) {
            float x = base[i][0], y = base[i][1], z = base[i][2];
            rot(x, z, ax);
            rot(y, z, ay);
            const float p = 3.8f / (3.8f - z);
            px_[i] = cx + x * p * rad;
            py_[i] = cy + y * p * rad;
        }
        for (int i = 0; i < kOctV; ++i)
            for (int j = i + 1; j < kOctV; ++j) {
                if ((i ^ 1) == j || (i ^ 2) == j || (i ^ 4) == j) continue;
                edge(c, px_[i], py_[i], px_[j], py_[j]);
            }
    }
    float ax_ = 0.0f, ay_ = 0.0f, az_ = 0.0f, pulse_ = 0.0f;
    float rmsL_ = 0.0f, rmsR_ = 0.0f;
};
}  // namespace

std::unique_ptr<VizModule> makeHyperViz() { return std::unique_ptr<VizModule>(new HyperViz()); }

}  // namespace expander