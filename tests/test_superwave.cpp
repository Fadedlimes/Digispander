#include "test_util.h"

#include <cmath>
#include <vector>

#include "superwave/SuperWaveModule.h"

using namespace expander;

namespace {

// Render one block with a sustained NoteOn (note 60, vel 100) and return the
// RMS of the mix (L+R)/2 over the tail of the block (skip attack transient).
double rmsTail(SuperWaveModule& m, int frames = 512, int skip = 256) {
    m.prepare(48000.0, frames);
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    std::vector<float> L(static_cast<size_t>(frames)), R(static_cast<size_t>(frames));
    m.process(&on, 1, in.data(), in.data(), L.data(), R.data(), frames);
    double sum = 0.0;
    int cnt = 0;
    for (int i = skip; i < frames; ++i) {
        const double mono = 0.5 * (L[static_cast<size_t>(i)] + R[static_cast<size_t>(i)]);
        sum += mono * mono;
        ++cnt;
    }
    return std::sqrt(sum / static_cast<double>(cnt));
}

// Peak magnitude over a block (for finiteness + change detection).
double peakAbs(SuperWaveModule& m, int frames = 512) {
    m.prepare(48000.0, frames);
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    std::vector<float> L(static_cast<size_t>(frames)), R(static_cast<size_t>(frames));
    m.process(&on, 1, in.data(), in.data(), L.data(), R.data(), frames);
    double p = 0.0;
    for (int i = 0; i < frames; ++i) {
        p = std::max(p, static_cast<double>(std::fabs(L[static_cast<size_t>(i)])));
        p = std::max(p, static_cast<double>(std::fabs(R[static_cast<size_t>(i)])));
    }
    return p;
}

// Peak of L and R separately (for L/R independence check).
void peakLR(SuperWaveModule& m, double& pL, double& pR, int frames = 512) {
    m.prepare(48000.0, frames);
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    std::vector<float> L(static_cast<size_t>(frames)), R(static_cast<size_t>(frames));
    m.process(&on, 1, in.data(), in.data(), L.data(), R.data(), frames);
    pL = 0.0; pR = 0.0;
    for (int i = 0; i < frames; ++i) {
        pL = std::max(pL, static_cast<double>(std::fabs(L[static_cast<size_t>(i)])));
        pR = std::max(pR, static_cast<double>(std::fabs(R[static_cast<size_t>(i)])));
    }
}

// Render `blocks` consecutive blocks with the note held (no re-trigger) and
// return the maximum consecutive-block RMS difference. With DETUNE=0 and
// DRIFT=0 the tone is steady (near-zero diff after ADSR settles); with DRIFT>0
// the slowly-varying per-oscillator detune produces ongoing block-to-block
// variation because the drift phase persists across blocks (it does not reset).
double driftBlockDiff(SuperWaveModule& m, int frames = 512, int blocks = 16) {
    m.prepare(48000.0, frames);
    m.setParam(2, 0.0);  // DETUNE = 0 so only drift modulates the tone
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    std::vector<float> L(static_cast<size_t>(frames)), R(static_cast<size_t>(frames));
    m.process(&on, 1, in.data(), in.data(), L.data(), R.data(), frames);
    auto blockRms = [&]() -> double {
        m.process(nullptr, 0, in.data(), in.data(), L.data(), R.data(), frames);
        double sum = 0.0;
        for (int i = 0; i < frames; ++i) {
            const double mono = 0.5 * (L[static_cast<size_t>(i)] + R[static_cast<size_t>(i)]);
            sum += mono * mono;
        }
        return std::sqrt(sum / static_cast<double>(frames));
    };
    // Let ADSR/filter settle for 2 blocks.
    (void)blockRms();
    (void)blockRms();
    double prev = blockRms();
    double maxDiff = 0.0;
    for (int b = 0; b < blocks - 2; ++b) {
        const double r = blockRms();
        maxDiff = std::max(maxDiff, std::fabs(r - prev));
        prev = r;
    }
    return maxDiff;
}

}  // namespace

TEST(superwave_voices_rms_consistent) {
    // Increasing VOICES 1 -> 7 must not collapse RMS output (energy normalized).
    double prev = 0.0;
    bool first = true;
    bool monotoneEnough = true;
    for (double vc = 1.0; vc <= 7.0; vc += 1.0) {
        SuperWaveModule m;
        m.setParam(1, (vc - 1.0) / 6.0);  // VOICES 1..7
        const double r = rmsTail(m);
        if (!first) {
            if (r < prev * 0.35) monotoneEnough = false;  // no collapse
        }
        prev = r; first = false;
    }
    CHECK(monotoneEnough);
}

TEST(superwave_mix_changes_side_content) {
    // MIX 0.0 (center only) vs 1.0 (sides bloom) must measurably differ.
    SuperWaveModule m0; m0.setParam(12, 0.0);   // MIX = 0
    SuperWaveModule m1; m1.setParam(12, 1.0);   // MIX = 1
    const double p0 = peakAbs(m0);
    const double p1 = peakAbs(m1);
    CHECK(std::fabs(p1 - p0) > 1e-4);
}

TEST(superwave_drift_evolves_across_blocks) {
    SuperWaveModule m; m.setParam(7, 1.0);  // DRIFT = 1
    CHECK(driftBlockDiff(m) > 1e-3);
}

TEST(superwave_drift_zero_is_static) {
    SuperWaveModule m; m.setParam(7, 0.0);  // DRIFT = 0
    CHECK(driftBlockDiff(m) < 5e-3);
}

TEST(superwave_lr_filter_states_independent) {
    // Stereo spread (width=1) should produce measurably different L/R peaks,
    // proving L/R filter states are independent (not a shared Biquad).
    SuperWaveModule m; m.setParam(13, 1.0);  // WIDTH = 1
    double pL = 0.0, pR = 0.0;
    peakLR(m, pL, pR);
    CHECK(std::fabs(pL - pR) > 1e-4);
}

TEST(superwave_output_finite) {
    SuperWaveModule m;
    // Stress: all params at 1.0, high resonance, max voices.
    for (int i = 0; i < 16; ++i) m.setParam(i, 1.0);
    const double p = peakAbs(m);
    CHECK(std::isfinite(p));
    CHECK(p < 5.0);
}

TEST(superwave_waveforms_distinct) {
    // Saw (0), square (1), triangle (2) must produce measurably different spectra/RMS.
    SuperWaveModule ms; ms.setParam(0, 0.0);   // WAVE = saw
    SuperWaveModule mq; mq.setParam(0, 0.5);   // WAVE = square
    SuperWaveModule mt; mt.setParam(0, 1.0);   // WAVE = tri
    const double rs = rmsTail(ms);
    const double rq = rmsTail(mq);
    const double rt = rmsTail(mt);
    CHECK(std::fabs(rs - rq) > 1e-4);
    CHECK(std::fabs(rq - rt) > 1e-4);
    CHECK(std::fabs(rs - rt) > 1e-4);
    CHECK(std::isfinite(rs) && std::isfinite(rq) && std::isfinite(rt));
}
