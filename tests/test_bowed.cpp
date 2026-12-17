#include "test_util.h"

#include <cmath>
#include <functional>
#include <vector>

#include "BowedModule.h"
#include "ParameterMap.h"

using namespace expander;

namespace {

struct SchedEv {
    int at;   // sample offset
    bool on;  // true = NoteOn, false = NoteOff
    int note;
};

// Multi-note schedule render (256-sample blocks, events at block start).
void renderSched(BowedModule& m, const std::vector<SchedEv>& evs, int totalSamples,
                 std::vector<float>& L, std::vector<float>& R) {
    L.assign(static_cast<size_t>(totalSamples), 0.0f);
    R.assign(static_cast<size_t>(totalSamples), 0.0f);
    std::vector<float> in(256, 0.0f);
    size_t ei = 0;
    for (int off = 0; off < totalSamples; off += 256) {
        const int c = std::min(256, totalSamples - off);
        MidiEvent buf[16];
        int cnt = 0;
        while (ei < evs.size() && evs[ei].at < off + c && cnt < 16) {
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

std::vector<float> renderNote(int note, int seconds, const std::function<void(BowedModule&)>& setup,
                              double noteOffSec = -1.0, std::vector<float>* rout = nullptr) {
    BowedModule m;
    m.prepare(48000.0, 256);
    if (setup) setup(m);
    std::vector<SchedEv> evs = {{0, true, note}};
    if (noteOffSec >= 0.0) evs.push_back({static_cast<int>(noteOffSec * 48000.0), false, note});
    std::vector<float> L, R;
    renderSched(m, evs, seconds * 48000, L, R);
    if (rout != nullptr) *rout = R;
    return L;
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
double peakAbs(const std::vector<float>& v) {
    double p = 0.0;
    for (float x : v) p = std::max(p, static_cast<double>(std::fabs(x)));
    return p;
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
// Pitch by Goertzel peak search in [0.94*f0, 1.06*f0] (robust for the
// harmonic-rich bowed waveform where autocorrelation picks harmonics).
double estFreqG(const std::vector<float>& v, int a, int b, double f0) {
    double best = -1.0, bestF = f0;
    for (double f = f0 * 0.94; f <= f0 * 1.06; f *= 1.0025) {
        const double g = goertzel(v, a, b, f);
        if (g > best) {
            best = g;
            bestF = f;
        }
    }
    return bestF;
}
double midiHz(int n) { return 440.0 * std::pow(2.0, (n - 69) / 12.0); }

}  // namespace

TEST(bowed_param_table) {
    BowedModule m;
    CHECK(std::string(m.id()) == "bowed");
    CHECK(m.numParams() == 16);
    CHECK(m.numConfigParams() == 0);
    const ParamSpec* ps = m.params();
    CHECK(std::string(ps[0].name) == "BOW VEL");
    CHECK(ps[0].def == 0.70);
    CHECK(std::string(ps[1].name) == "PRESSURE");
    CHECK(ps[1].def == 0.55);
    CHECK(std::string(ps[2].name) == "BOW POS");
    CHECK(ps[2].min == 0.05 && ps[2].max == 0.50 && ps[2].def == 0.16);
    CHECK(std::string(ps[3].name) == "ROSIN");
    CHECK(ps[3].def == 0.25);
    CHECK(std::string(ps[4].name) == "BODY");
    CHECK(ps[4].def == 0.55);
    CHECK(std::string(ps[5].name) == "DAMPING");
    CHECK(ps[5].def == 0.35);
    CHECK(std::string(ps[6].name) == "VIB AMT");
    CHECK(ps[6].def == 0.18);
    CHECK(std::string(ps[7].name) == "OCTAVE");
    CHECK(ps[7].min == -2.0 && ps[7].max == 2.0);
    CHECK(std::string(ps[8].name) == "ATK");
    CHECK(ps[8].min == 2.0 && ps[8].max == 800.0 && ps[8].def == 55.0);
    CHECK(std::string(ps[12].name) == "CUTOFF");
    CHECK(ps[12].min == 20.0 && ps[12].max == 18000.0 && ps[12].def == 18000.0);
    CHECK(std::string(ps[13].name) == "RESO");
    CHECK(ps[13].min == 0.5 && ps[13].max == 8.5 && ps[13].def == 0.707);
    CHECK(std::string(ps[14].name) == "WIDTH");
    CHECK(ps[14].def == 0.35);
    CHECK(std::string(ps[15].name) == "VOL");
    CHECK(ps[15].min == -60.0 && ps[15].max == 0.0 && ps[15].def == 0.0);
}

TEST(bowed_pitch_accuracy) {
    for (int note : {36, 48, 60, 72}) {
        const auto L = renderNote(note, 1, nullptr);
        CHECK(allFinite(L));
        // Immediate bow-bite/pre-seed energy (loopback 256-frame check).
        CHECK(rmsWindow(L, 0, 256) > 1e-3);
        CHECK(rmsWindow(L, 24000, 48000) > 0.02);
        CHECK(peakAbs(L) < 2.0);
        const double f0 = midiHz(note);
        const double est = estFreqG(L, 14400, 33600, f0);
        CHECK(std::fabs(est - f0) < 0.02 * f0);
    }
}

TEST(bowed_stability_matrix) {
    // BOW VEL x PRESSURE x BOW POS x DAMPING: finite, bounded, pitched
    // cleanly everywhere (no dropouts, squeals, or NaNs).
    const double f0 = midiHz(60);
    for (double bv : {0.3, 0.7, 1.0})
        for (double pr : {0.2, 0.55, 1.0})
            for (double pos : {0.06, 0.16, 0.40})
                for (double damp : {0.0, 0.5, 1.0}) {
                    const auto L = renderNote(60, 1, [=](BowedModule& m) {
                        const ParamSpec* ps = m.params();
                        m.setParam(0, bv);
                        m.setParam(1, pr);
                        m.setParam(2, valueToNorm(ps[2], pos));
                        m.setParam(5, damp);
                    });
                    CHECK(allFinite(L));
                    CHECK(peakAbs(L) < 2.0);
                    CHECK(rmsWindow(L, 24000, 48000) > 0.02);
                    const double est = estFreqG(L, 14400, 33600, f0);
                    CHECK(std::fabs(est - f0) < 0.03 * f0);
                }
}

TEST(bowed_pos_body_rosin_vib) {
    const double f0 = midiHz(60);
    // BOW POS comb: ponticello (0.06) vs sul tasto (0.45) -- H6/H1 falls ~2.5x
    // toward tasto (node near 7th harmonic), H2 rises strongly at tasto.
    // Ponticello (0.06): bright, H6/H1 high. Tasto (0.45): mellow, H6/H1 low.
    auto renderPos = [&](double pos) {
        return renderNote(60, 1, [=](BowedModule& m) {
            const ParamSpec* ps = m.params();
            m.setParam(2, valueToNorm(ps[2], pos));
        });
    };
    const auto pont = renderPos(0.06);
    const auto tasto = renderPos(0.45);
    CHECK(allFinite(pont));
    CHECK(allFinite(tasto));
    // Ponticello has stronger 6th/7th harmonics (comb filter peak)
    CHECK(goertzel(pont, 14400, 33600, 6.0 * f0) > 1.5 * goertzel(tasto, 14400, 33600, 6.0 * f0));
    CHECK(goertzel(pont, 14400, 33600, 7.0 * f0) > 1.5 * goertzel(tasto, 14400, 33600, 7.0 * f0));
    // Tasto suppresses even harmonics relative to ponticello
    CHECK(goertzel(pont, 14400, 33600, 2.0 * f0) > 1.5 * goertzel(tasto, 14400, 33600, 2.0 * f0));

    // BODY: wooden bank enriches the ~190 Hz / ~430 Hz body modes.
    // Measured ~1.6x energy increase at BODY=1.0 vs 0.0.
    auto renderBody = [](double amt) {
        return renderNote(60, 1, [=](BowedModule& m) { m.setParam(4, amt); });
    };
    const auto dry = renderBody(0.0);
    const auto bodied = renderBody(1.0);
    CHECK(allFinite(bodied));
    const double e0 = goertzel(dry, 14400, 33600, 190.0) + goertzel(dry, 14400, 33600, 430.0);
    const double e1 = goertzel(bodied, 14400, 33600, 190.0) + goertzel(bodied, 14400, 33600, 430.0);
    CHECK(e1 > 1.5 * e0);

    // ROSIN: friction turbulence raises HF texture energy strongly.
    auto renderRosin = [](double amt) {
        return renderNote(60, 1, [=](BowedModule& m) { m.setParam(3, amt); });
    };
    const auto smooth = renderRosin(0.0);
    const auto gritty = renderRosin(1.0);
    CHECK(allFinite(gritty));
    CHECK(rmsWindow(gritty, 24000, 48000) > 0.01);
    CHECK(hfRatio(gritty, 24000, 48000) > 3.0 * hfRatio(smooth, 24000, 48000));

    // VIB AMT=1 at 6 Hz: FM sidebands at f0+/-6 Hz rise ~10x vs AMT=0.
    auto renderVib = [](double amt) {
        return renderNote(60, 2, [=](BowedModule& m) { m.setParam(6, amt); });
    };
    // NOTE: bowed vibrato rate is the fixed per-voice ~5.2 Hz oscillator;
    // the sideband check below uses +/-5.2 Hz offsets.
    auto sideband = [&](const std::vector<float>& v) {
        const double g0 = goertzel(v, 24000, 96000, f0);
        if (g0 <= 0.0) return 0.0;
        return (goertzel(v, 24000, 96000, f0 - 5.2) + goertzel(v, 24000, 96000, f0 + 5.2)) / g0;
    };
    const auto vibOff = renderVib(0.0);
    const auto vibOn = renderVib(1.0);
    CHECK(allFinite(vibOn));
    CHECK(sideband(vibOn) > 3.5 * sideband(vibOff));
}

TEST(bowed_width_root_release) {
    // WIDTH == 0: bit-identical mono. WIDTH == 0.8: balanced RMS.
    {
        std::vector<float> R;
        const auto L = renderNote(60, 1, [](BowedModule& m) { m.setParam(14, 0.0); }, -1.0, &R);
        CHECK(R.size() == L.size());
        bool identical = R.size() == L.size();
        for (size_t i = 0; identical && i < L.size(); ++i)
            if (L[i] != R[i]) identical = false;
        CHECK(identical);
        CHECK(rmsWindow(L, 24000, 48000) > 0.02);
    }
    {
        std::vector<float> R;
        const auto L = renderNote(60, 1, [](BowedModule& m) { m.setParam(14, 0.8); }, -1.0, &R);
        CHECK(allFinite(L));
        CHECK(allFinite(R));
        double mx = 0.0;
        for (size_t i = 0; i < L.size(); ++i)
            mx = std::max(mx, static_cast<double>(std::fabs(L[i] - R[i])));
        CHECK(mx > 1e-3);
        const double rl = rmsWindow(L, 12000, 48000);
        const double rr = rmsWindow(R, 12000, 48000);
        CHECK(rr > 0.0);
        const double ratio = rl / rr;
        CHECK(ratio > 0.90 && ratio < 1.10);
    }

    // Root (36) held under a rapid melody line: root energy survives.
    {
        BowedModule m;
        m.prepare(48000.0, 256);
        std::vector<SchedEv> evs = {{0, true, 36}};
        const int mel[] = {60, 62, 64, 65, 67, 72};
        for (int i = 0; i < 6; ++i) {
            const int t = 24000 + i * 7200;
            evs.push_back({t, true, mel[i]});
            evs.push_back({t + 3600, false, mel[i]});
        }
        std::vector<float> L, R;
        renderSched(m, evs, 120000, L, R);
        CHECK(allFinite(L));
        const int a = 24000 + 6 * 7200 + 12000;
        CHECK(goertzel(L, a, a + 24000, midiHz(36)) > 1000.0);
        CHECK(rmsWindow(L, a, a + 24000) > 0.02);
    }
    // Stress: all 8 voices held, new note 72 must not steal the bass (36).
    {
        BowedModule m;
        m.prepare(48000.0, 256);
        std::vector<SchedEv> evs;
        for (int n : {36, 41, 48, 53, 57, 60, 64, 67}) evs.push_back({0, true, n});
        evs.push_back({24000, true, 72});
        std::vector<float> L, R;
        renderSched(m, evs, 96000, L, R);
        CHECK(allFinite(L));
        CHECK(goertzel(L, 48000, 96000, midiHz(36)) > 5000.0);
        CHECK(goertzel(L, 48000, 96000, midiHz(72)) > 100000.0);
    }

    // CUTOFF attenuation + NoteOff release to silence (extreme corner).
    const auto dark = renderNote(60, 1, [](BowedModule& m) {
        const ParamSpec* ps = m.params();
        m.setParam(12, valueToNorm(ps[12], 200.0));
    });
    const auto bright = renderNote(60, 1, nullptr);
    CHECK(allFinite(dark));
    CHECK(hfRatio(dark, 24000, 48000) < 0.3 * hfRatio(bright, 24000, 48000));

    const auto ext = renderNote(60, 4,
                                [](BowedModule& m) {
                                    m.setParam(0, 1.0);  // BOW VEL
                                    m.setParam(1, 1.0);  // PRESSURE
                                    m.setParam(5, 0.0);  // DAMPING
                                },
                                0.5 /* note off at 0.5 s */);
    CHECK(allFinite(ext));
    CHECK(peakAbs(ext) < 2.0);
    const double sustain = rmsWindow(ext, 12000, 24000);
    CHECK(sustain > 0.02);
    const double tail = rmsWindow(ext, 48000 * 3 + 24000, 48000 * 4);
    CHECK(tail < 0.01 * sustain);
    CHECK(tail < 1e-4);
}
