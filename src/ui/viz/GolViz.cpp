#include "VizModule.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace expander {

namespace {
constexpr int kGolW = 158;
constexpr int kGolH = 25;

class GolViz : public VizModule {
public:
    const char* id() const override { return "gol"; }
    const char* name() const override { return "GOL"; }
    const char* description() const override { return "CONWAY LIFE - MIDI+PEAKS"; }
    void reset() override {
        gol_.fill(0);
        golNext_.fill(0);
        tick_ = 0;
    }
    void onNotes(const VizNoteEvent* notes, size_t count) override {
        for (size_t i = 0; i < count; ++i) {
            const int note = notes[i].note;
            const int ch = notes[i].channel;
            seed(24 + (note % 73), ch % kGolH, note % 4);
        }
    }
    void triggerBurst() override {
        for (int i = 0; i < 40; ++i)
            seed(kGolW / 2 + rand(15) - 7, kGolH / 2 + rand(9) - 4, rand(4));
    }
    void step(const VizAudioFrame& f, float dt) override {
        (void)dt;
        if ((tick_++ & 1) != 0) return;
        int population = 0;
        for (int y = 0; y < kGolH; ++y) {
            for (int x = 0; x < kGolW; ++x) {
                int n = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        n += gol_[static_cast<size_t>((y + dy + kGolH) % kGolH) * kGolW +
                                    static_cast<size_t>((x + dx + kGolW) % kGolW)];
                    }
                const uint8_t alive = gol_[static_cast<size_t>(y) * kGolW + static_cast<size_t>(x)];
                uint8_t next = 0;
                if (alive) { if (n == 2 || n == 3) next = 1; }
                else if (n == 3) next = 1;
                golNext_[static_cast<size_t>(y) * kGolW + static_cast<size_t>(x)] = next;
                population += next;
            }
        }
        gol_.swap(golNext_);
        if (f.transient > 0.02f) {
            const int sparks = 1 + static_cast<int>(f.transient * 8.0f);
            for (int i = 0; i < sparks; ++i) seed(rand(kGolW), rand(kGolH), rand(4));
        }
        if (population == 0 && (f.rmsL + f.rmsR) > 0.015f)
            seed(kGolW / 2 + rand(9) - 4, kGolH / 2 + rand(5) - 2, rand(4));
    }
    void render(VizCanvas& c) const override {
        for (int gy = 0; gy < kGolH; ++gy)
            for (int gx = 0; gx < kGolW; ++gx) {
                if (!gol_[static_cast<size_t>(gy) * kGolW + static_cast<size_t>(gx)]) continue;
                const int px0 = gx * 3, py0 = gy * 3;
                c.px(px0, py0); c.px(px0 + 1, py0); c.px(px0, py0 + 1); c.px(px0 + 1, py0 + 1);
            }
    }

private:
    int rand(int n) {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<int>((rng_ & 0xFFFFFFu) % static_cast<uint32_t>(n ? n : 1));
    }
    void seed(int gx, int gy, int kind) {
        auto set = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= kGolW || y >= kGolH) return;
            gol_[static_cast<size_t>(y) * kGolW + static_cast<size_t>(x)] = 1;
        };
        switch (kind) {
            case 0: set(gx, gy); set(gx + 1, gy + 1); set(gx + 2, gy + 1); set(gx, gy + 2); set(gx + 1, gy + 2); break;
            case 1: set(gx, gy); set(gx + 1, gy); set(gx + 2, gy); break;
            case 2: set(gx + 1, gy); set(gx + 2, gy); set(gx, gy + 1); set(gx + 1, gy + 1); set(gx + 1, gy + 2); break;
            default: set(gx, gy); set(gx + 1, gy); set(gx + 2, gy); set(gx + 1, gy + 1); set(gx + 1, gy + 2); break;
        }
    }
    std::array<uint8_t, kGolW * kGolH> gol_{};
    std::array<uint8_t, kGolW * kGolH> golNext_{};
    int tick_ = 0;
    uint32_t rng_ = 0x12345678u;
};
}  // namespace

std::unique_ptr<VizModule> makeGolViz() { return std::unique_ptr<VizModule>(new GolViz()); }

}  // namespace expander