#include "test_util.h"

#include <cmath>
#include <vector>

#include "ModuleRegistry.h"
#include "ParameterMap.h"
#include "RegisterModules.h"
#include "pd/PdModule.h"

using namespace expander;

namespace {

// Upper-harmonic ratio (harmonics 2..16 RMS / fundamental) via Hann-windowed
// Goertzel at exact multiples of f0, over samples [begin, begin+len).
double harmRatio(const std::vector<float>& x, size_t begin, size_t len, double f0, double sr) {
    const double P = 6.283185307179586;
    double fund2 = 0.0, upper2 = 0.0;
    for (int k = 1; k <= 16; ++k) {
        const double w = P * f0 * static_cast<double>(k) / sr;
        double re = 0.0, im = 0.0;
        for (size_t i = 0; i < len; ++i) {
            const double win = 0.5 - 0.5 * std::cos(P * static_cast<double>(i) / static_cast<double>(len - 1));
            const double s = static_cast<double>(x[begin + i]) * win;
            re += s * std::cos(w * static_cast<double>(i));
            im -= s * std::sin(w * static_cast<double>(i));
        }
        const double mag2 = re * re + im * im;
        if (k == 1) fund2 = mag2; else upper2 += mag2;
    }
    if (fund2 <= 0.0) return 0.0;
    return std::sqrt(upper2 / fund2);
}

float rmsWin(const std::vector<float>& x, size_t begin, size_t len) {
    double acc = 0.0;
    for (size_t i = 0; i < len; ++i) { const double v = x[begin + i]; acc += v * v; }
    return static_cast<float>(std::sqrt(acc / static_cast<double>(len)));
}

double normFor(const Module* m, int slot, double value) {
    return valueToNorm(m->params()[slot], value);
}

// Render a held pd note for `seconds`, collecting block 0..end into `out`.
void renderPdHeld(PdModule& pd, std::vector<float>& out, int secondsBlocks) {
    out.clear();
    std::vector<float> L(512, 0.0f), R(512, 0.0f);
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.channel = 0; on.a = 60; on.b = 100;
    pd.process(&on, 1, nullptr, nullptr, L.data(), R.data(), 512);
    out.insert(out.end(), L.begin(), L.end());
    for (int b = 1; b < secondsBlocks; ++b) {
        pd.process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 512);
        out.insert(out.end(), L.begin(), L.end());
    }
}

void setupPd(PdModule& pd, int wave1, double dcwAmt, double dcwEnvVal,
             double dcwDecMs, double ringMixNorm) {
    pd.prepare(48000.0, 512);
    pd.setParam(7, 0.5);  // OCTAVE 0
    pd.setParam(5, 0.0);  // DETUNE 0 (lines phase-locked unless stated)
    pd.setParam(1, static_cast<double>(wave1) / 7.0);   // WAVE 1
    pd.setParam(2, 5.0 / 7.0);                           // WAVE 2 = RES-SAW
    pd.setParam(0, dcwAmt);                              // DCW AMT
    pd.setParam(3, normFor(&pd, 3, dcwEnvVal));          // DCW ENV value
    pd.setParam(4, normFor(&pd, 4, dcwDecMs));           // DCW DEC ms
    pd.setParam(6, ringMixNorm);                         // RING/MIX
    pd.setParam(8, normFor(&pd, 8, 2.5));                // ATK fast
    pd.setParam(9, normFor(&pd, 9, 2000.0));             // DEC long
    pd.setParam(10, 1.0);                                // SUS = 100%
    pd.setParam(11, normFor(&pd, 11, 2000.0));           // REL long
    pd.setParam(12, 1.0);                                // CUTOFF 18000 wide open
    pd.setParam(13, normFor(&pd, 13, 0.707));            // RESO flat
    pd.setParam(15, 1.0);                                // VOL 0 dB
}

}  // namespace

TEST(pd_cz_sine_collapse_and_resonant_sweep) {
    const double f0 = 440.0 * std::pow(2.0, (60 - 69) / 12.0);
    std::vector<float> x;

    // DCW AMT = 0, DCW ENV = 0: pure sine fundamental, minimal harmonics.
    {
        PdModule pd;
        setupPd(pd, 0 /*SAW*/, 0.0, 0.0, 280.0, 0.0);
        renderPdHeld(pd, x, 40);
    }
    const double sineRatio = harmRatio(x, 8192, 8192, f0, 48000.0);
    CHECK(sineRatio < 0.05);

    // RES-SAW with DCW AMT = 1 (cutoff wide open): strong upper-harmonic
    // formant energy from the windowed resonant carrier.
    {
        PdModule pd;
        setupPd(pd, 5 /*RES-SAW*/, 1.0, 0.0, 280.0, 0.0);
        renderPdHeld(pd, x, 40);
    }
    const double resRatio = harmRatio(x, 8192, 8192, f0, 48000.0);
    CHECK(resRatio > 0.5);
    CHECK(resRatio > sineRatio * 5.0);
}

TEST(pd_cz_dcw_env_decays_timbre) {
    const double f0 = 440.0 * std::pow(2.0, (60 - 69) / 12.0);
    PdModule pd;
    setupPd(pd, 0 /*SAW*/, 0.0, 1.0 /*DCW ENV +1*/, 30.0 /*DCW DEC 30 ms*/, 0.0);
    std::vector<float> x;
    renderPdHeld(pd, x, 120);  // ~1.28 s
    const double early = harmRatio(x, 1024, 4096, f0, 48000.0);
    const double late = harmRatio(x, 40960, 4096, f0, 48000.0);
    CHECK(early > late * 3.0);
    CHECK(late < 0.2);
}

TEST(pd_cz_ring_modulation) {
    const double f0 = 440.0 * std::pow(2.0, (60 - 69) / 12.0);
    std::vector<float> xBlend, xRing;
    {
        PdModule pd;
        setupPd(pd, 0 /*SAW*/, 0.6, 0.0, 280.0, 0.25);  // blend zone
        pd.setParam(2, 0.0);                            // WAVE 2 = SAW (locked lines)
        renderPdHeld(pd, xBlend, 40);
    }
    {
        PdModule pd;
        setupPd(pd, 0 /*SAW*/, 0.6, 0.0, 280.0, 1.0);   // full ring
        pd.setParam(2, 0.0);
        renderPdHeld(pd, xRing, 40);
    }
    const double blendRatio = harmRatio(xBlend, 8192, 8192, f0, 48000.0);
    const double ringRatio = harmRatio(xRing, 8192, 8192, f0, 48000.0);
    CHECK(ringRatio > blendRatio + 0.3);
}

namespace {

std::vector<float> runStratim(double fDRSec, double relOfsVal, bool releaseMode) {
    registerBuiltinModules();
    auto m = createModule("stratim");
    m->prepare(48000.0, 256);
    auto N = [&](int slot, double v) { return valueToNorm(m->params()[slot], v); };
    m->setParam(0, 0.0);                              // OSC CFG SAW/SAW
    m->setParam(5, N(5, 200.0));                      // CUTOFF base 200 Hz
    m->setParam(6, 0.0);                              // RESO 0
    m->setParam(7, N(7, 0.6));                        // ENVMOD +0.6
    m->setParam(8, N(8, 0.002));                      // ATK
    m->setParam(9, N(9, 0.01));                       // DEC (amp) fast
    m->setParam(10, 1.0);                             // SUS (amp) 100%
    m->setParam(11, N(11, 2.0));                      // REL (amp) long
    m->setParam(12, N(12, 0.001));                    // F.ATK 1 ms
    m->setParam(13, N(13, fDRSec));                   // F.D/R
    m->setParam(14, releaseMode ? 1.0 : 0.0);         // F.SUS
    m->setConfigParam(0, valueToNorm(m->configParams()[0], relOfsVal));  // F.REL OFS

    std::vector<float> out;
    std::vector<float> L(256, 0.0f), R(256, 0.0f);
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.channel = 0; on.a = 60; on.b = 100;
    m->process(&on, 1, nullptr, nullptr, L.data(), R.data(), 256);
    out.insert(out.end(), L.begin(), L.end());
    if (!releaseMode) {
        for (int b = 1; b < 100; ++b) {  // ~0.53 s held
            m->process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 256);
            out.insert(out.end(), L.begin(), L.end());
        }
    } else {
        for (int b = 1; b < 40; ++b) {  // ~0.21 s settle at sustain
            m->process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 256);
            out.insert(out.end(), L.begin(), L.end());
        }
        MidiEvent off{};
        off.type = MidiEvent::NoteOff; off.channel = 0; off.a = 60; off.b = 0;
        m->process(&off, 1, nullptr, nullptr, L.data(), R.data(), 256);
        out.insert(out.end(), L.begin(), L.end());
        for (int b = 1; b < 80; ++b) {
            m->process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 256);
            out.insert(out.end(), L.begin(), L.end());
        }
    }
    return out;
}

}  // namespace

TEST(stratim_fdr_governs_decay_and_release) {
    // Decay: short F.D/R is far darker by 0.25-0.35 s than long F.D/R (OFS 0).
    const auto decShort = runStratim(0.02, 0.0, false);
    const auto decLong = runStratim(0.4, 0.0, false);
    const float decShortRms = rmsWin(decShort, 12000, 4800);
    const float decLongRms = rmsWin(decLong, 12000, 4800);
    CHECK(decShortRms < decLongRms * 0.5f);

    // Release with OFS = 0 follows F.D/R identically (note-off tail window).
    const auto relShort = runStratim(0.02, 0.0, true);
    const auto relLong = runStratim(0.4, 0.0, true);
    const size_t relBase = 40 * 256;  // first sample after note-off block start
    const float relShortRms = rmsWin(relShort, relBase + 3840, 4800);
    const float relLongRms = rmsWin(relLong, relBase + 3840, 4800);
    CHECK(relShortRms < relLongRms * 0.5f);

    // F.REL OFS = +1 (x4 release) keeps the tail ringing vs OFS = 0.
    const auto relOfs0 = runStratim(0.1, 0.0, true);
    const auto relOfsP = runStratim(0.1, 1.0, true);
    CHECK(rmsWin(relOfsP, relBase + 3840, 4800) > rmsWin(relOfs0, relBase + 3840, 4800) * 1.3f);

    // OFS does not touch decay: F.D/R decay windows match for OFS -1 vs +1.
    const auto decOfsM = runStratim(0.1, -1.0, false);
    const auto decOfsP = runStratim(0.1, 1.0, false);
    const float dm = rmsWin(decOfsM, 7200, 4800);
    const float dp = rmsWin(decOfsP, 7200, 4800);
    CHECK(dp > dm * 0.75f && dp < dm * 1.33f);
}

TEST(pd_width_chorus_balance) {
    // WIDTH=0: pure dry centered mono - L/R bit-identical even with detuned
    // lines crossed into ring modulation (no panning drift of any kind).
    // WIDTH=0.8: chorus decorrelates L/R while keeping average energy equal.
    auto run = [](double widthNorm, std::vector<float>& outL, std::vector<float>& outR, int blocks) {
        PdModule pd;
        pd.prepare(48000.0, 512);
        pd.setParam(7, 0.5);  // OCTAVE 0
        pd.setParam(5, 0.5);  // DETUNE 0.5 (lines drift apart)
        pd.setParam(1, 0.0);  // WAVE 1 SAW
        pd.setParam(2, 0.0);  // WAVE 2 SAW
        pd.setParam(0, 0.5);  // DCW AMT
        pd.setParam(3, normFor(&pd, 3, 0.0));   // DCW ENV 0
        pd.setParam(4, normFor(&pd, 4, 280.0));
        pd.setParam(6, 0.75);  // RING/MIX in ring zone
        pd.setParam(8, normFor(&pd, 8, 2.5));
        pd.setParam(9, normFor(&pd, 9, 2000.0));
        pd.setParam(10, 1.0);
        pd.setParam(11, normFor(&pd, 11, 2000.0));
        pd.setParam(12, 1.0);
        pd.setParam(13, normFor(&pd, 13, 0.707));
        pd.setParam(14, widthNorm);  // WIDTH
        pd.setParam(15, 1.0);
        outL.clear(); outR.clear();
        std::vector<float> L(512, 0.0f), R(512, 0.0f);
        MidiEvent on{};
        on.type = MidiEvent::NoteOn; on.channel = 0; on.a = 60; on.b = 100;
        pd.process(&on, 1, nullptr, nullptr, L.data(), R.data(), 512);
        outL.insert(outL.end(), L.begin(), L.end());
        outR.insert(outR.end(), R.begin(), R.end());
        for (int b = 1; b < blocks; ++b) {
            pd.process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 512);
            outL.insert(outL.end(), L.begin(), L.end());
            outR.insert(outR.end(), R.begin(), R.end());
        }
    };

    std::vector<float> L0, R0;
    run(0.0, L0, R0, 40);
    float maxDiff0 = 0.0f;
    for (size_t i = 0; i < L0.size(); ++i) maxDiff0 = std::max(maxDiff0, std::fabs(L0[i] - R0[i]));
    CHECK(maxDiff0 == 0.0f);

    std::vector<float> L8, R8;
    run(0.8, L8, R8, 300);  // ~3.2 s: > one full 0.45 Hz chorus LFO period
    const float rmsL = rmsWin(L8, 0, L8.size());
    const float rmsR = rmsWin(R8, 0, R8.size());
    CHECK(rmsL > 0.0f && rmsR > 0.0f);
    const float ratio = rmsL / rmsR;
    CHECK(ratio > 0.85f && ratio < 1.15f);
    float maxDiff8 = 0.0f;
    for (size_t i = 0; i < L8.size(); ++i) maxDiff8 = std::max(maxDiff8, std::fabs(L8[i] - R8[i]));
    CHECK(maxDiff8 > 1e-4f);  // true stereo decorrelation, not dual-mono
}
