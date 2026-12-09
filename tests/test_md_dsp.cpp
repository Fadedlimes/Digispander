// Phase 2A verification for the vendored OP-XY-MNMD Machinedrum DSP.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "MdMachines.h"
#include "MdVoiceRunner.h"
#include "test_util.h"

using namespace expander::md;

namespace {

double rms(const std::vector<float>& x, int from, int n) {
    double s = 0.0;
    for (int i = from; i < from + n; ++i) s += static_cast<double>(x[i]) * x[i];
    return std::sqrt(s / std::max(1, n));
}

float peak(const std::vector<float>& x) {
    float p = 0.0f;
    for (float v : x) p = std::max(p, std::fabs(v));
    return p;
}

void runOne(MdFamily fam, int idx, double sr, int block) {
    MdVoiceRunner r;
    r.prepare(sr);
    r.setFamily(fam);
    r.trigger(idx, 60, 1.0f, 0.0f);
    const int frames = static_cast<int>(sr * 2.0);
    std::vector<float> L(frames), R(frames);
    int done = 0;
    while (done < frames) {
        const int n = std::min(block, frames - done);
        r.process(L.data() + done, R.data() + done, n);
        done += n;
    }
    bool finite = true, nonzero = false;
    for (int i = 0; i < frames; ++i) {
        if (!std::isfinite(L[i]) || !std::isfinite(R[i])) finite = false;
        if (std::fabs(L[i]) > 1e-6f || std::fabs(R[i]) > 1e-6f) nonzero = true;
    }
    CHECK(finite);
    CHECK(nonzero);
    const double head = rms(L, 0, frames / 4);
    const double tail = rms(L, frames * 3 / 4, frames / 4);
    CHECK(head > 1e-4);
    CHECK(tail < head * 1.5 + 1e-6);
}

void exerciseFamily(MdFamily fam, double sr) {
    const int n = mdFamilyCount(fam);
    for (int i = 0; i < n; ++i) {
        for (int block : {13, 64, 512}) runOne(fam, i, sr, block);
    }
}

}  // namespace

TEST(md_thump_44100) { exerciseFamily(MdFamily::THUMP, 44100.0); }
TEST(md_thump_48000) { exerciseFamily(MdFamily::THUMP, 48000.0); }
TEST(md_alloy_44100) { exerciseFamily(MdFamily::ALLOY, 44100.0); }
TEST(md_alloy_48000) { exerciseFamily(MdFamily::ALLOY, 48000.0); }

TEST(md_variant_isolation) {
    // TRX-CH vs TRX-OH, PI-RC vs PI-CC vs PI-HH must differ.
    auto render = [](MdFamily f, int idx, std::vector<float>& out) {
        MdState s{};
        ::md::Common c{};
        mdReset(f, idx, s, c, 1);
        mdTrigger(f, idx, s, c);
        opxy::i32 p[8] = {};
        for (int i = 0; i < 8; ++i) p[i] = 64 << 24;
        opxy::u32 pitch[opxy::block_frames];
        for (auto& x : pitch) x = 25479004u;
        out.assign(opxy::block_frames * 8, 0.0f);
        for (int b = 0; b < 8; ++b) {
            opxy::i32 blk[opxy::block_frames];
            mdRender(f, idx, s, c, blk, p, pitch);
            for (unsigned i = 0; i < opxy::block_frames; ++i) out[b * opxy::block_frames + i] = blk[i] / 2147483648.0f;
        }
    };
    auto energy = [](const std::vector<float>& v) {
        double e = 0.0;
        for (float x : v) e += static_cast<double>(x) * x;
        return e;
    };
    std::vector<float> bd, b2, rc, cc, hh;
    render(MdFamily::THUMP, 0, bd); render(MdFamily::THUMP, 1, b2);
    render(MdFamily::ALLOY, 9, rc); render(MdFamily::ALLOY, 10, cc); render(MdFamily::ALLOY, 6, hh);
    CHECK(peak(bd) > 0.0f);
    CHECK(std::fabs(energy(bd) - energy(b2)) > 1e-6);
    CHECK(std::fabs(peak(rc) - peak(cc)) > 1e-4f);
    CHECK(std::fabs(peak(rc) - peak(hh)) > 1e-4f);
}

TEST(md_hat_choke) {
    // An open hat started before a closed hat is choked by it.
    MdState oh{}, ch{};
    ::md::Common c{};
    mdReset(MdFamily::ALLOY, 4, oh, c, 1);  // TRX-OH
    mdTrigger(MdFamily::ALLOY, 4, oh, c);
    mdReset(MdFamily::ALLOY, 3, ch, c, 1);  // TRX-CH
    mdTrigger(MdFamily::ALLOY, 3, ch, c);

    opxy::i32 p[8] = {};
    for (int i = 0; i < 8; ++i) p[i] = 64 << 24;
    opxy::u32 pitch[opxy::block_frames];
    for (auto& x : pitch) x = 25479004u;

    opxy::i32 blk[opxy::block_frames];
    mdRender(MdFamily::ALLOY, 4, oh, c, blk, p, pitch);  // prime open hat (choke = 0)
    mdRender(MdFamily::ALLOY, 3, ch, c, blk, p, pitch);  // closed hat -> ++closed_hats
    double ohE = 0.0;
    for (int b = 0; b < 8; ++b) {
        mdRender(MdFamily::ALLOY, 4, oh, c, blk, p, pitch);  // now choked
        for (unsigned i = 0; i < opxy::block_frames; ++i) { const double v = blk[i] / 2147483648.0; ohE += v * v; }
    }
    MdState oh2{};
    ::md::Common c2{};
    mdReset(MdFamily::ALLOY, 4, oh2, c2, 1);
    mdTrigger(MdFamily::ALLOY, 4, oh2, c2);
    double ohAloneE = 0.0;
    for (int b = 0; b < 8; ++b) {
        mdRender(MdFamily::ALLOY, 4, oh2, c2, blk, p, pitch);
        for (unsigned i = 0; i < opxy::block_frames; ++i) { const double v = blk[i] / 2147483648.0; ohAloneE += v * v; }
    }
    CHECK(ohAloneE > 1e-8);
    CHECK(ohE < ohAloneE * 0.25);
}
TEST(md_drive_preserves_headroom) {
    MdVoiceRunner clean, driven;
    clean.prepare(48000.0);
    driven.prepare(48000.0);
    clean.setFamily(MdFamily::THUMP);
    driven.setFamily(MdFamily::THUMP);
    clean.setPageB(20.0f, 20000.0f, 0.0f, 0.0f, 0.0f);
    driven.setPageB(20.0f, 20000.0f, 0.0f, 0.0f, 0.0f);
    clean.setDrive(0.0f);
    driven.setDrive(1.0f);
    clean.trigger(0, 60, 1.0f, 0.0f);
    driven.trigger(0, 60, 1.0f, 0.0f);
    std::vector<float> Lc(1024), Rc(1024), Ld(1024), Rd(1024);
    clean.process(Lc.data(), Rc.data(), 1024);
    driven.process(Ld.data(), Rd.data(), 1024);
    CHECK(peak(Lc) > 0.1f);
    CHECK(peak(Ld) >= peak(Lc) * 0.9f);
    CHECK(peak(Ld) <= 1.05f);
}
