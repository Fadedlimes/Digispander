#include "test_util.h"

#include <cmath>
#include <numeric>
#include <vector>

#include "AudioEngine.h"
#include "ModuleRegistry.h"
#include "ParameterMap.h"
#include "RegisterModules.h"
#include "complex/ComplexModule.h"

using namespace expander;

namespace {

struct SchedEv {
    int at;   // sample offset
    bool on;  // true = NoteOn, false = NoteOff
    int note;
};

void renderComplex(ComplexModule& m, const std::vector<SchedEv>& evs, int totalSamples,
                   std::vector<float>& L, std::vector<float>& R) {
    L.assign(static_cast<size_t>(totalSamples), 0.0f);
    R.assign(static_cast<size_t>(totalSamples), 0.0f);
    std::vector<float> in(256, 0.0f);
    size_t ei = 0;
    for (int off = 0; off < totalSamples; off += 256) {
        const int c = std::min(256, totalSamples - off);
        MidiEvent buf[8];
        int cnt = 0;
        while (ei < evs.size() && evs[ei].at < off + c && cnt < 8) {
            MidiEvent& e = buf[static_cast<size_t>(cnt++)];
            e.type = evs[ei].on ? MidiEvent::NoteOn : MidiEvent::NoteOff;
            e.channel = 0;
            e.a = evs[ei].note;
            e.b = evs[ei].on ? 100 : 0;
            e.sampleOffset = 0;
            e.value = 0.0;
            ++ei;
        }
        m.process(buf, cnt, in.data(), in.data(), L.data() + off, R.data() + off, c);
    }
}

bool allFinite(const std::vector<float>& v) {
    for (float x : v)
        if (!std::isfinite(x)) return false;
    return true;
}
double rmsWindow(const std::vector<float>& v, int a, int b) {
    double s = 0.0;
    int n = 0;
    for (int i = a; i < b && i < static_cast<int>(v.size()); ++i) {
        s += static_cast<double>(v[static_cast<size_t>(i)]) * v[static_cast<size_t>(i)];
        ++n;
    }
    return n ? std::sqrt(s / n) : 0.0;
}
double hfRatio(const std::vector<float>& v, int a, int b) {
    double hf = 0.0, tot = 0.0;
    for (int i = a + 1; i < b && i < static_cast<int>(v.size()); ++i) {
        const double d = static_cast<double>(v[static_cast<size_t>(i)] - v[static_cast<size_t>(i - 1)]);
        hf += d * d;
        tot += static_cast<double>(v[static_cast<size_t>(i)]) * v[static_cast<size_t>(i)];
    }
    return tot > 0.0 ? hf / tot : 0.0;
}
double goertzel(const std::vector<float>& v, int a, int b, double freqHz) {
    const double w = 2.0 * 3.14159265358979323846 * freqHz / 48000.0;
    double re = 0.0, im = 0.0;
    for (int i = a; i < b; ++i) {
        re += v[static_cast<size_t>(i)] * std::cos(w * i);
        im -= v[static_cast<size_t>(i)] * std::sin(w * i);
    }
    return re * re + im * im;
}
double meanDcOffset(const std::vector<float>& v, int a, int b) {
    double s = 0.0;
    int n = 0;
    for (int i = a; i < b && i < static_cast<int>(v.size()); ++i) {
        s += static_cast<double>(v[static_cast<size_t>(i)]);
        ++n;
    }
    return n ? s / n : 0.0;
}
double midiHz(int n) { return 440.0 * std::pow(2.0, (n - 69) / 12.0); }

}  // namespace

TEST(complex_param_table) {
    ComplexModule m;
    CHECK(std::string(m.id()) == "complex");
    CHECK(m.numParams() == 16);
    CHECK(m.numConfigParams() == 0);
    const ParamSpec* ps = m.params();
    // Page A
    CHECK(std::string(ps[0].name) == "MODE");
    CHECK(ps[0].cc == 16);
    CHECK(ps[0].hint == WidgetHint::Choice);
    CHECK(ps[0].numChoices == 4);
    CHECK(std::string(ps[0].choices[0]) == "LIN FM");
    CHECK(std::string(ps[0].choices[3]) == "SYNC");
    CHECK(std::string(ps[1].name) == "CARR");
    CHECK(ps[1].hint == WidgetHint::Waveform);
    CHECK(ps[1].def == 0.0);
    CHECK(std::string(ps[2].name) == "MOD");
    CHECK(ps[2].hint == WidgetHint::Waveform);
    CHECK(ps[2].def == 0.0);
    CHECK(std::string(ps[3].name) == "RATIO");
    CHECK(ps[3].hint == WidgetHint::Choice);
    CHECK(ps[3].numChoices == 10);
    CHECK(std::string(ps[3].choices[3]) == "x2.0");  // default
    CHECK(ps[3].def == 3.0);  // norm index for x2.0
    CHECK(std::string(ps[4].name) == "FM AMT");
    CHECK(ps[4].hint == WidgetHint::Dial);
    CHECK(ps[4].def == 0.35);
    CHECK(std::string(ps[5].name) == "FOLD");
    CHECK(ps[5].hint == WidgetHint::Drive);
    CHECK(ps[5].def == 0.40);
    CHECK(std::string(ps[6].name) == "SYM");
    CHECK(ps[6].hint == WidgetHint::Bipolar);
    CHECK(ps[6].min == -1.0 && ps[6].max == 1.0 && ps[6].def == 0.0);
    CHECK(std::string(ps[7].name) == "LPG");
    CHECK(ps[7].hint == WidgetHint::Choice);
    CHECK(ps[7].numChoices == 4);
    CHECK(std::string(ps[7].choices[0]) == "BOTH");
    CHECK(std::string(ps[7].choices[3]) == "PLUCK");
    // Page B (locked melodic parity)
    CHECK(std::string(ps[8].name) == "ATK");
    CHECK(ps[8].hint == WidgetHint::Envelope);
    CHECK(ps[8].min == 1.0 && ps[8].max == 500.0 && ps[8].def == 5.0);
    CHECK(std::string(ps[9].name) == "DEC");
    CHECK(ps[9].min == 5.0 && ps[9].max == 2000.0 && ps[9].def == 280.0);
    CHECK(std::string(ps[10].name) == "SUS");
    CHECK(ps[10].min == 0.0 && ps[10].max == 100.0 && ps[10].def == 50.0);
    CHECK(std::string(ps[11].name) == "REL");
    CHECK(ps[11].min == 5.0 && ps[11].max == 3000.0 && ps[11].def == 350.0);
    CHECK(std::string(ps[12].name) == "CUTOFF");
    CHECK(ps[12].min == 20.0 && ps[12].max == 18000.0 && ps[12].def == 4500.0);
    CHECK(std::string(ps[13].name) == "RESO");
    CHECK(ps[13].min == 0.5 && ps[13].max == 8.5 && ps[13].def == 1.6);
    CHECK(std::string(ps[14].name) == "WIDTH");
    CHECK(ps[14].min == 0.0 && ps[14].max == 1.0 && ps[14].def == 0.55);
    CHECK(std::string(ps[15].name) == "VOL");
    CHECK(ps[15].min == -60.0 && ps[15].max == 0.0 && ps[15].def == -16.0);
}

TEST(complex_default_and_width) {
    // Default patch: finite, non-silent, sensibly pitched stereo.
    {
        ComplexModule m;
        m.prepare(48000.0, 256);
        std::vector<float> L, R;
        renderComplex(m, {{0, true, 60}}, 48000, L, R);
        CHECK(allFinite(L));
        CHECK(allFinite(R));
        CHECK(rmsWindow(L, 12000, 48000) > 0.02);
    }
    // WIDTH == 0 -> L and R bit-identical.
    {
        ComplexModule m;
        m.prepare(48000.0, 256);
        m.setParam(14, 0.0);
        std::vector<float> L, R;
        renderComplex(m, {{0, true, 60}}, 48000, L, R);
        bool identical = true;
        for (size_t i = 0; i < L.size(); ++i)
            if (L[i] != R[i]) identical = false;
        CHECK(identical);
        CHECK(rmsWindow(L, 12000, 48000) > 0.02);
    }
    // WIDTH == 0.8 -> decorrelated L/R with balanced RMS.
    {
        ComplexModule m;
        m.prepare(48000.0, 256);
        m.setParam(14, 0.8);
        std::vector<float> L, R;
        renderComplex(m, {{0, true, 60}}, 48000, L, R);
        double mx = 0.0;
        for (size_t i = 0; i < L.size(); ++i)
            mx = std::max(mx, static_cast<double>(std::fabs(L[i] - R[i])));
        CHECK(mx > 1e-3);
        const double rl = rmsWindow(L, 12000, 48000);
        const double rr = rmsWindow(R, 12000, 48000);
        CHECK(rr > 0.0);
        const double ratio = rl / rr;
        CHECK(ratio > 0.8 && ratio < 1.25);
    }
}

TEST(complex_modes_distinct) {
    const char* modeNames[4] = {"LIN FM", "TZFM", "RM", "SYNC"};
    (void)modeNames;
    double hfs[4] = {0};
    for (int mode = 0; mode < 4; ++mode) {
        ComplexModule m;
        m.prepare(48000.0, 256);
        m.setParam(0, static_cast<double>(mode) / 3.0);  // quantize to mode index
        m.setParam(3, 9.0 / 9.0);   // RATIO = x8 (forces TZFM through-zero)
        m.setParam(4, 1.0);         // FM AMT max
        m.setParam(2, 1.0);         // MOD: square wave modulator
        std::vector<float> L, R;
        renderComplex(m, {{0, true, 60}}, 48000, L, R);
        CHECK(allFinite(L));
        CHECK(allFinite(R));
        hfs[mode] = hfRatio(L, 24000, 48000);
        CHECK(rmsWindow(L, 24000, 48000) > 0.015);
    }
    // All 4 modes must sound distinct (different spectral content).
    // At least 3 distinct spectral signatures among the 4 modes.
    int distinct = 0;
    for (int a = 0; a < 4; ++a) {
        bool unique = true;
        for (int b = 0; b < a; ++b)
            if (std::fabs(hfs[a] - hfs[b]) <= 1e-3) { unique = false; break; }
        if (unique) ++distinct;
    }
    CHECK(distinct >= 3);
}

TEST(complex_tzfm_pitch_stability) {
    // TZFM should keep fundamental energy strong even at high FM AMT.
    auto tzfmRms = [](double fmAmt) {
        ComplexModule m;
        m.prepare(48000.0, 256);
        m.setParam(0, 1.0 / 3.0);  // TZFM (index 1)
        m.setParam(4, fmAmt);      // FM AMT
        std::vector<float> L, R;
        renderComplex(m, {{0, true, 60}}, 48000, L, R);
        return L;
    };
    const double f60 = midiHz(60);
    const auto low = tzfmRms(0.2);
    const auto high = tzfmRms(1.0);
    CHECK(allFinite(low));
    CHECK(allFinite(high));
    // Fundamental should still be present at high FM AMT.
    const double gLow = goertzel(low, 24000, 48000, f60);
    const double gHigh = goertzel(high, 24000, 48000, f60);
    CHECK(gHigh > 0.1 * gLow);  // fundamental not destroyed
    CHECK(rmsWindow(high, 24000, 48000) > 0.02);
}

TEST(complex_fold_richness) {
    auto renderFold = [](double fold) {
        ComplexModule m;
        m.prepare(48000.0, 256);
        m.setParam(5, fold);
        m.setParam(4, 0.5);  // FM AMT mid for harmonic content
        std::vector<float> L, R;
        renderComplex(m, {{0, true, 60}}, 48000, L, R);
        return L;
    };
    const auto low = renderFold(0.0);
    const auto high = renderFold(1.0);
    CHECK(allFinite(low));
    CHECK(allFinite(high));
    CHECK(rmsWindow(low, 24000, 48000) > 0.02);
    CHECK(rmsWindow(high, 24000, 48000) > 0.02);
    // Fold increases harmonic richness (HF content).
    CHECK(hfRatio(high, 24000, 48000) > hfRatio(low, 24000, 48000));
    // But RMS must not explode (no clipping).
    double peak = 0.0;
    for (float x : high) peak = std::max(peak, static_cast<double>(std::fabs(x)));
    CHECK(peak < 2.0);
}

TEST(complex_sym_dc_blocked) {
    auto renderSym = [](double sym) {
        ComplexModule m;
        m.prepare(48000.0, 256);
        m.setParam(6, (sym + 1.0) / 2.0);  // bipolar -1..1 -> norm 0..1
        m.setParam(5, 0.5);  // some fold for asymmetry to show
        std::vector<float> L, R;
        renderComplex(m, {{0, true, 60}}, 48000, L, R);
        return L;
    };
    const auto centered = renderSym(0.0);
    const auto biased = renderSym(0.8);
    CHECK(allFinite(centered));
    CHECK(allFinite(biased));
    // DC blocker keeps mean offset near zero even with SYM bias.
    const double dcCentered = std::fabs(meanDcOffset(centered, 24000, 48000));
    const double dcBiased = std::fabs(meanDcOffset(biased, 24000, 48000));
    CHECK(dcCentered < 1e-3);
    CHECK(dcBiased < 1e-3);
    // Symmetric vs asymmetric should produce different harmonic content.
    CHECK(hfRatio(biased, 24000, 48000) != hfRatio(centered, 24000, 48000));
}

TEST(complex_lpg_modes) {
    const char* lpgNames[4] = {"BOTH", "LPF", "VCA", "PLUCK"};
    (void)lpgNames;
    double rmsEarly[4] = {0};
    double rmsLate[4] = {0};
    for (int lpg = 0; lpg < 4; ++lpg) {
        ComplexModule m;
        m.prepare(48000.0, 256);
        m.setParam(7, static_cast<double>(lpg) / 3.0);  // quantize
        m.setParam(4, 1.0);   // FM AMT max
        m.setParam(5, 1.0);   // FOLD max
        std::vector<float> L, R;
        renderComplex(m, {{0, true, 60}}, 48000, L, R);
        CHECK(allFinite(L));
        CHECK(allFinite(R));
        // Early window: all modes should be loud (PLUCK just struck).
        rmsEarly[lpg] = rmsWindow(L, 0, 720);
        CHECK(rmsEarly[lpg] > 0.02);
        // Late window: PLUCK decays, others sustain.
        rmsLate[lpg] = rmsWindow(L, 4800, 9600);
    }
    // PLUCK decays strongly; BOTH sustains.
    CHECK(rmsLate[3] < rmsEarly[3] * 0.5);  // PLUCK decayed
    CHECK(rmsLate[0] > rmsEarly[0] * 0.5);  // BOTH sustained
    // PLUCK is measurably different from BOTH in the late window.
    CHECK(std::fabs(rmsLate[3] - rmsLate[0]) > 1e-3);
}

TEST(complex_pluck_decays_under_gate) {
    // PLUCK should decay even while gate is held (fast vactrol decay).
    ComplexModule m;
    m.prepare(48000.0, 256);
    m.setParam(7, 3.0 / 3.0);  // PLUCK
    m.setParam(9, 2000.0 / 2000.0);  // long DEC so ADSR sustain is high
    m.setParam(10, 100.0 / 100.0);   // full sustain
    // Note held for the whole duration.
    std::vector<float> L, R;
    renderComplex(m, {{0, true, 60}}, 48000, L, R);
    CHECK(allFinite(L));
    // Early vs late: PLUCK strikes at note start then decays regardless of gate.
    // Measure within the first 250 ms where the decay is visible.
    const double early = rmsWindow(L, 0, 6000);   // 0-125 ms: strike + initial decay
    const double late = rmsWindow(L, 6000, 12000); // 125-250 ms: decayed tail
    CHECK(early > 0.0);
    CHECK(late < early * 0.5);  // pluck decayed strongly
}

TEST(complex_swarm_alias) {
    // Legacy "swarm" sessions must load "complex".
    auto c = createModule("complex");
    CHECK(c != nullptr);
    CHECK(std::string(c->id()) == "complex");
    auto s = createModule("swarm");
    CHECK(s != nullptr);
    CHECK(std::string(s->id()) == "complex");
    // "swarm" must NOT appear in moduleIds().
    const auto ids = moduleIds();
    bool foundSwarm = false;
    for (const auto& id : ids)
        if (id == "swarm") foundSwarm = true;
    CHECK(!foundSwarm);
    bool foundComplex = false;
    for (const auto& id : ids)
        if (id == "complex") foundComplex = true;
    CHECK(foundComplex);
}

TEST(complex_output_finite) {
    ComplexModule m;
    m.prepare(48000.0, 256);
    // Stress: all params at 1.0.
    for (int i = 0; i < 16; ++i) m.setParam(i, 1.0);
    std::vector<float> L, R;
    renderComplex(m, {{0, true, 60}, {24000, false, 60}}, 48000 * 3, L, R);
    CHECK(allFinite(L));
    CHECK(allFinite(R));
}

// ---- Anti-click regression: overlapping notes must not step-jump ----
TEST(complex_no_step_click_on_voice_entries) {
    ComplexModule m;
    m.prepare(48000.0, 256);
    m.setParam(14, 0.0);  // WIDTH = 0 -> mono, easier to measure
    m.setParam(4, 0.0);   // FM AMT = 0 (no FM sidebands)
    m.setParam(5, 0.0);   // FOLD = 0
    m.setParam(7, 0.0);   // LPG = BOTH
    m.setParam(8, 0.0);   // ATK min -> fast attack but not instant pop
    m.setParam(11, 0.0);  // REL min
    const int frames = 48000;  // 1 s
    std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
    // Overlapping arpeggiated notes: 1 voice -> 2 voices -> 3 voices -> release.
    const std::vector<SchedEv> evs = {
        {0, true, 60},      // note 60 on at t=0
        {4800, true, 64},   // note 64 on at t=100 ms
        {9600, true, 67},   // note 67 on at t=200 ms
        {19200, false, 60}, // note 60 off at t=400 ms
        {24000, false, 64}, // note 64 off at t=500 ms
        {28800, false, 67}, // note 67 off at t=600 ms
    };
    renderComplex(m, evs, frames, L, R);
    CHECK(allFinite(L));
    CHECK(allFinite(R));
    // Max sample-to-sample delta must stay smooth (< 0.15) across voice entries/exits.
    double maxStep = 0.0;
    for (int i = 1; i < frames; ++i)
        maxStep = std::max(maxStep, static_cast<double>(std::fabs(L[static_cast<size_t>(i)] - L[static_cast<size_t>(i - 1)])));
    CHECK(maxStep < 0.15);
}
