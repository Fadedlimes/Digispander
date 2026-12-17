#include "test_util.h"

#include <cmath>
#include <functional>
#include <vector>

#include "ParameterMap.h"
#include "SwarmModule.h"

using namespace expander;

namespace {

struct SchedEv {
    int at;   // sample offset
    bool on;  // true = NoteOn, false = NoteOff
    int note;
};

// Render an event schedule in 256-sample blocks (events applied at block
// start, mirroring SwarmModule::process semantics).
void renderSwarm(SwarmModule& m, const std::vector<SchedEv>& evs, int totalSamples,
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
double midiHz(int n) { return 440.0 * std::pow(2.0, (n - 69) / 12.0); }

}  // namespace

TEST(swarm_param_table) {
    SwarmModule m;
    CHECK(std::string(m.id()) == "swarm");
    CHECK(m.numParams() == 16);
    CHECK(m.numConfigParams() == 0);
    const ParamSpec* ps = m.params();
    CHECK(std::string(ps[0].name) == "WAVE");
    CHECK(ps[0].def == 0.55);
    CHECK(ps[0].hint == WidgetHint::Waveform);
    CHECK(std::string(ps[1].name) == "CLUSTER");
    CHECK(ps[1].hint == WidgetHint::Choice);
    CHECK(ps[1].numChoices == 6);
    CHECK(ps[1].choices != nullptr);
    if (ps[1].choices != nullptr && ps[1].numChoices == 6) {
        CHECK(std::string(ps[1].choices[0]) == "UNISON");
        CHECK(std::string(ps[1].choices[5]) == "CHAOS");
    }
    CHECK(std::string(ps[2].name) == "SPREAD");
    CHECK(ps[2].def == 0.30);
    CHECK(std::string(ps[5].name) == "CUTOFF");
    CHECK(ps[5].min == 20.0 && ps[5].max == 18000.0 && ps[5].def == 3200.0);
    CHECK(std::string(ps[6].name) == "RESO");
    CHECK(ps[6].min == 0.5 && ps[6].max == 8.5 && ps[6].def == 1.4);
    CHECK(std::string(ps[7].name) == "ENVMOD");
    CHECK(std::string(ps[12].name) == "CROSS");
    CHECK(ps[12].def == 0.0);
    CHECK(std::string(ps[13].name) == "WIDTH");
    CHECK(ps[13].def == 0.65);
    CHECK(std::string(ps[14].name) == "OCTAVE");
    CHECK(ps[14].min == -2.0 && ps[14].max == 2.0);
    CHECK(std::string(ps[15].name) == "VOL");
    CHECK(ps[15].min == -60.0 && ps[15].max == 0.0 && ps[15].def == 0.0);
}

TEST(swarm_default_and_width) {
    // Default patch: finite, non-silent, sensibly pitched stereo.
    {
        SwarmModule m;
        m.prepare(48000.0, 256);
        std::vector<float> L, R;
        renderSwarm(m, {{0, true, 60}}, 48000, L, R);
        CHECK(allFinite(L));
        CHECK(allFinite(R));
        CHECK(rmsWindow(L, 12000, 48000) > 0.02);
    }
    // WIDTH == 0 -> L and R bit-identical (equal-power gains all sqrt(0.5),
    // identical stereo filter states fed identical signal).
    {
        SwarmModule m;
        m.prepare(48000.0, 256);
        m.setParam(13, 0.0);
        std::vector<float> L, R;
        renderSwarm(m, {{0, true, 60}}, 48000, L, R);
        bool identical = true;
        for (size_t i = 0; i < L.size(); ++i)
            if (L[i] != R[i]) identical = false;
        CHECK(identical);
        CHECK(rmsWindow(L, 12000, 48000) > 0.02);
    }
    // WIDTH == 0.8 -> decorrelated L/R with balanced RMS.
    {
        SwarmModule m;
        m.prepare(48000.0, 256);
        m.setParam(13, 0.8);
        std::vector<float> L, R;
        renderSwarm(m, {{0, true, 60}}, 48000, L, R);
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

TEST(swarm_spread_harm) {
    auto renderHarm = [](double spread) {
        SwarmModule m;
        m.prepare(48000.0, 256);
        const ParamSpec* ps = m.params();
        m.setParam(1, valueToNorm(ps[1], 4.0));  // CLUSTER = HARM (index 4)
        m.setParam(2, spread);
        m.setParam(4, 0.0);  // FLUTTER off: isolate SPREAD
        std::vector<float> L, R;
        renderSwarm(m, {{0, true, 60}}, 48000, L, R);
        return L;
    };
    const auto tight = renderHarm(0.0);
    const auto wide = renderHarm(1.0);
    CHECK(allFinite(tight));
    CHECK(allFinite(wide));
    CHECK(rmsWindow(tight, 24000, 48000) > 0.02);
    CHECK(rmsWindow(wide, 24000, 48000) > 0.02);
    // Harmonic stack at full spread spreads spectral energy upward.
    CHECK(hfRatio(wide, 24000, 48000) > 2.0 * hfRatio(tight, 24000, 48000));
}

TEST(swarm_slew_glide) {
    // Note 48 sounds, is released, then note 72 is triggered with
    // SWARM=0.8: the new voice's 9 oscillators seed from lastNoteHz_
    // (48's base Hz) and converge staggered toward 72.
    SwarmModule m;
    m.prepare(48000.0, 256);
    m.setParam(3, 0.8);  // SWARM
    const int t0 = 24000 + 72000;  // trigger sample for note 72 (2.0 s)
    std::vector<float> L, R;
    renderSwarm(m, {{0, true, 48}, {24000, false, 48}, {t0, true, 72}}, t0 + 168000, L, R);
    CHECK(allFinite(L));
    const double f48 = midiHz(48), f72 = midiHz(72);
    // Early window (first 0.1 s after trigger): energy still centred near
    // the previous note, dominant frequency well below the settled one.
    const double g48e = goertzel(L, t0, t0 + 4800, f48);
    const double g72e = goertzel(L, t0, t0 + 4800, f72);
    CHECK(g48e > 4.0 * g72e);
    // Late window (2.0-2.5 s after trigger): cluster settled on note 72.
    const double g48l = goertzel(L, t0 + 96000, t0 + 120000, f48);
    const double g72l = goertzel(L, t0 + 96000, t0 + 120000, f72);
    CHECK(g72l > 4.0 * g48l);
    CHECK(rmsWindow(L, t0 + 96000, t0 + 120000) > 0.02);
}

TEST(swarm_envmod_cross_release) {
    // ENVMOD == 0: static cutoff only -- monotonic attenuation and no
    // envelope bump (brightness must not rise during the attack).
    auto renderCut = [](double cutHz) {
        SwarmModule m;
        m.prepare(48000.0, 256);
        const ParamSpec* ps = m.params();
        m.setParam(7, 0.0);  // ENVMOD = 0
        m.setParam(5, valueToNorm(ps[5], cutHz));
        std::vector<float> L, R;
        renderSwarm(m, {{0, true, 60}}, 48000, L, R);
        return L;
    };
    const auto dark = renderCut(200.0);
    const auto bright = renderCut(18000.0);
    CHECK(allFinite(dark));
    CHECK(allFinite(bright));
    CHECK(hfRatio(dark, 24000, 48000) < 0.3 * hfRatio(bright, 24000, 48000));

    // CROSS = 1 measurably alters harmonic content (finite, still sounding).
    auto renderCross = [](double cr) {
        SwarmModule m;
        m.prepare(48000.0, 256);
        m.setParam(12, cr);
        std::vector<float> L, R;
        renderSwarm(m, {{0, true, 60}}, 48000, L, R);
        return L;
    };
    const auto c0 = renderCross(0.0);
    const auto c1 = renderCross(1.0);
    CHECK(allFinite(c1));
    CHECK(rmsWindow(c1, 24000, 48000) > 0.02);
    const double h0 = hfRatio(c0, 24000, 48000);
    const double h1 = hfRatio(c1, 24000, 48000);
    CHECK(std::fabs(h1 - h0) > 0.3 * h0);

    // NoteOff decays to silence, no NaNs.
    SwarmModule m;
    m.prepare(48000.0, 256);
    std::vector<float> L, R;
    renderSwarm(m, {{0, true, 60}, {24000, false, 60}}, 48000 * 3, L, R);
    CHECK(allFinite(L));
    CHECK(allFinite(R));
    CHECK(rmsWindow(L, 12000, 24000) > 0.02);
    CHECK(rmsWindow(L, 48000 * 2 + 24000, 48000 * 3) < 1e-4);
}
