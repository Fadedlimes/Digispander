#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "AudioEngine.h"  // StereoFrame, VizNoteEvent (pure C++ core, no JUCE)

namespace expander {

// One analysis snapshot handed to a VizModule each tick.
struct VizAudioFrame {
    float rmsL = 0.0f;
    float rmsR = 0.0f;
    float peak = 0.0f;
    float transient = 0.0f;
    float lowE = 0.0f;
    float midE = 0.0f;
    float highE = 0.0f;
    // 8 log-spaced perceptual spectrum bands [0..1]:
    // ~20-60, 60-150, 150-350, 350-800, 800-1.8k, 1.8k-4k, 4k-9k, 9k-20k Hz.
    std::array<float, 8> bands{};
    float centroid = 0.0f;  // normalized spectral centroid [0..1]
    float dominantHz = 0.0f;  // dominant peak frequency in Hz (0 when silent)
    const StereoFrame* history = nullptr;
    size_t historyCount = 0;
    size_t historyHead = 0;
    double sampleRate = 48000.0;
    bool clockActive = false;
    double bpm = 120.0;
};

// Non-owning, strictly-clipped 1-bit canvas. All coordinates are stage-relative
// and every draw is clipped to [0..width) x [0..height) AND the backing fb.
class VizCanvas {
public:
    VizCanvas(std::vector<bool>& fb, int fbW, int fbH, int x, int y, int w, int h)
        : fb_(fb), fbW_(fbW), fbH_(fbH), x_(x), y_(y), w_(w), h_(h) {}

    int width() const { return w_; }
    int height() const { return h_; }

    void px(int x, int y, bool on = true) {
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
        const int gx = x_ + x, gy = y_ + y;
        if (gx < 0 || gy < 0 || gx >= fbW_ || gy >= fbH_) return;
        fb_[static_cast<size_t>(gy) * fbW_ + static_cast<size_t>(gx)] = on;
    }
    void hline(int x, int y, int len, bool on = true) {
        for (int i = 0; i < len; ++i) px(x + i, y, on);
    }
    void vline(int x, int y, int len, bool on = true) {
        for (int i = 0; i < len; ++i) px(x, y + i, on);
    }
    void line(int x0, int y0, int x1, int y1, bool on = true) {
        int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        for (;;) {
            px(x0, y0, on);
            if (x0 == x1 && y0 == y1) break;
            const int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
    void rect(int x, int y, int w, int h, bool filled = false, bool on = true) {
        if (filled) {
            for (int j = 0; j < h; ++j) hline(x, y + j, w, on);
        } else {
            hline(x, y, w, on);
            hline(x, y + h - 1, w, on);
            vline(x, y, h, on);
            vline(x + w - 1, y, h, on);
        }
    }
    void ditherPx(int x, int y) { if (kBayer[y & 3][x & 3] < 4) px(x, y); }
    void dither(int x, int y, int w, int h) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) ditherPx(x + i, y + j);
    }
    void clear() {
        for (int j = 0; j < h_; ++j) hline(0, j, w_, false);
    }
    bool getPx(int x, int y) const {
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return false;
        const int gx = x_ + x, gy = y_ + y;
        if (gx < 0 || gy < 0 || gx >= fbW_ || gy >= fbH_) return false;
        return fb_[static_cast<size_t>(gy) * fbW_ + static_cast<size_t>(gx)];
    }
    void togglePx(int x, int y) { px(x, y, !getPx(x, y)); }

    static constexpr int kBayer[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

private:
    std::vector<bool>& fb_;
    int fbW_, fbH_;
    int x_, y_, w_, h_;
};

// Abstract visualizer. Pure C++20, no JUCE, no heap in step()/render().
class VizModule {
public:
    virtual ~VizModule() = default;
    virtual const char* id() const = 0;
    virtual const char* name() const = 0;
    virtual const char* description() const = 0;
    virtual bool includeInAutoDefault() const { return true; }
    virtual void reset() {}
    virtual void onNotes(const VizNoteEvent* notes, size_t count) { (void)notes; (void)count; }
    virtual void triggerBurst() {}
    virtual void step(const VizAudioFrame& frame, float dt) { (void)frame; (void)dt; }
    virtual void render(VizCanvas& canvas) const = 0;
};

}  // namespace expander