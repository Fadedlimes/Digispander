#include "test_util.h"

#include <cmath>
#include <vector>

#include "FluteModule.h"
#include "ParameterMap.h"

using namespace expander;

namespace {

// Render `note` for `seconds` in 256-sample blocks; optional param setup
// and a NoteOff at noteOffSec (-1 = never). Returns mono L; if rout !=
// nullptr, *rout receives the R channel.
std::vector<float> renderFlute(int note, int seconds, const std::function<void(FluteModule&)>& setup,
                               double noteOffSec = -1.0, std::vector<float>* rout = nullptr) {
    FluteModule m;
    m.prepare(48000.0, 256);
    if (setup) setup(m);
    const int N = seconds * 48000;
    std::vector<float> L(static_cast<size_t>(N), 0.0f), R(static_cast<size_t>(N), 0.0f);
    std::vector<float> in(256, 0.0f);
    bool sentOn = false, sentOff = false;
    for (int off = 0; off < N; off += 256) {
        const int c = std::min(256, N - off);
        MidiEvent ev{};
        ev.type = MidiEvent::NoteOn;
        ev.channel = 0;
        ev.a = note;
        ev.b = 100;
        ev.sampleOffset = 0;
        ev.value = 0.0;
        const MidiEvent* ep = nullptr;
        int cnt = 0;
        if (!sentOn) {
            ep = &ev;
            cnt = 1;
            sentOn = true;
        }
        if (noteOffSec >= 0.0 && !sentOff && off >= static_cast<int>(noteOffSec * 48000.0)) {
            ev.type = MidiEvent::NoteOff;
            ev.b = 0;
            ep = &ev;
            cnt = 1;
            sentOff = true;
        }
        m.process(ep, cnt, in.data(), in.data(), L.data() + off, R.data() + off, c);
    }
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
// Autocorrelation pitch estimate over [a, a+len), lag search 20 Hz..2 kHz.
// Earliest local-maximum lag reaching >= 85% of the global max (avoids
// subharmonic lag multiples winning the argmax).
double estFreq(const std::vector<float>& v, int a, int len) {
    const int minLag = 48000 / 2000, maxLag = 48000 / 20;
    std::vector<double> ac(static_cast<size_t>(maxLag) + 2, -1e100);
    double best = -1e100;
    for (int lag = minLag; lag <= maxLag && a + lag + len < static_cast<int>(v.size()); ++lag) {
        double s = 0.0;
        for (int i = 0; i < len; ++i)
            s += static_cast<double>(v[static_cast<size_t>(a + i)]) * v[static_cast<size_t>(a + i + lag)];
        ac[static_cast<size_t>(lag)] = s;
        if (s > best) best = s;
    }
    for (int lag = minLag + 1; lag <= maxLag; ++lag) {
        const double cur = ac[static_cast<size_t>(lag)];
        if (cur >= 0.85 * best && cur >= ac[static_cast<size_t>(lag - 1)] &&
            cur >= ac[static_cast<size_t>(lag + 1)])
            return 48000.0 / lag;
    }
    return 0.0;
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

struct SchedEv {
    int at;
    bool on;
    int note;
};
// Multi-note schedule render (256-sample blocks, events at block start).
void renderSched(FluteModule& m, const std::vector<SchedEv>& evs, int totalSamples,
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

// Windowed-RMS modulation depth (std/mean of 20 ms RMS windows).
double rmsModDepth(const std::vector<float>& v, int a, int b) {
    std::vector<double> w;
    double mean = 0.0;
    for (int s = a; s + 960 <= b; s += 960) {
        const double r = rmsWindow(v, s, s + 960);
        w.push_back(r);
        mean += r;
    }
    if (w.empty() || mean <= 0.0) return 0.0;
    mean /= static_cast<double>(w.size());
    double var = 0.0;
    for (double x : w) var += (x - mean) * (x - mean);
    return std::sqrt(var / static_cast<double>(w.size())) / mean;
}

}  // namespace

TEST(flute_param_table) {
    FluteModule m;
    CHECK(std::string(m.id()) == "flute");
    CHECK(m.numParams() == 16);
    CHECK(m.numConfigParams() == 0);
    const ParamSpec* ps = m.params();
    CHECK(std::string(ps[0].name) == "BREATH");
    CHECK(ps[0].def == 0.70);
    CHECK(std::string(ps[1].name) == "STEAM");
    CHECK(ps[1].min == 0.0 && ps[1].max == 1.0 && ps[1].def == 0.40);
    CHECK(std::string(ps[2].name) == "NOISE");
    CHECK(ps[2].def == 0.35);
    CHECK(std::string(ps[3].name) == "OVERBLOW");
    CHECK(std::string(ps[4].name) == "DAMPING");
    CHECK(ps[4].def == 0.40);
    CHECK(std::string(ps[5].name) == "VIB RATE");
    CHECK(ps[5].def == 4.8);
    CHECK(std::string(ps[11].name) == "REL");
    CHECK(ps[11].def == 250.0);
    CHECK(std::string(ps[14].name) == "WIDTH");
    CHECK(ps[14].def == 0.30);
    CHECK(std::string(ps[7].name) == "OCTAVE");
    CHECK(ps[7].min == -2.0 && ps[7].max == 2.0);
    CHECK(std::string(ps[12].name) == "CUTOFF");
    CHECK(ps[12].min == 20.0 && ps[12].max == 18000.0 && ps[12].def == 18000.0);
    CHECK(std::string(ps[13].name) == "RESO");
    CHECK(ps[13].min == 0.5 && ps[13].max == 8.5);
    CHECK(std::string(ps[15].name) == "VOL");
    CHECK(ps[15].min == -60.0 && ps[15].max == 0.0);
}

TEST(flute_default_patch_pitched) {
    for (int note : {36, 60, 72}) {
        const auto L = renderFlute(note, 1, nullptr);
        CHECK(allFinite(L));
        // Speaks immediately (attack air transient / bore prefill), well
        // above the loopback non-silence threshold.
        CHECK(rmsWindow(L, 0, 256) > 1e-3);
        // Sustained pitched tone in the second half-second.
        CHECK(rmsWindow(L, 24000, 48000) > 0.05);
        CHECK(peakAbs(L) < 2.0);
        const double f0 = midiHz(note);
        const double est = estFreq(L, 14400, 9600);
        CHECK(std::fabs(est - f0) < 0.02 * f0);  // within 2% (measured <= 0.9%)
    }
}

TEST(flute_stability_matrix) {
    // Wide-range acoustic stability: no NaNs, bounded, still pitched at
    // every corner of BREATH x STEAM x NOISE x DAMPING.
    const double f0 = midiHz(60);
    for (double breath : {0.3, 0.7, 1.0})
        for (double steam : {0.0, 0.5, 1.0})
            for (double noise : {0.0, 0.5, 1.0})
                for (double damping : {0.0, 0.5, 1.0}) {
                    const auto L = renderFlute(60, 1, [=](FluteModule& m) {
                        m.setParam(0, breath);
                        m.setParam(1, steam);
                        m.setParam(2, noise);
                        m.setParam(4, damping);
                    });
                    CHECK(allFinite(L));
                    CHECK(peakAbs(L) < 2.0);
                    CHECK(rmsWindow(L, 24000, 48000) > 0.02);
                    const double est = estFreq(L, 14400, 4800);
                    CHECK(std::fabs(est - f0) < 0.03 * f0);
                }
}

TEST(flute_overblow_boosts_harmonic) {
    // OVERBLOW smoothly crossfades steam injection + output from the
    // fundamental pipe to the independent 2nd-harmonic pipe: energy at
    // 2*f0 rises by orders of magnitude with no inharmonic blow-up, and
    // the sounded pitch settles cleanly on 2*f0.
    const auto lo = renderFlute(60, 1, [](FluteModule& m) { m.setParam(3, 0.0); });
    const auto hi = renderFlute(60, 1, [](FluteModule& m) { m.setParam(3, 1.0); });
    CHECK(allFinite(lo));
    CHECK(allFinite(hi));
    const double f0 = midiHz(60);
    const double g1hi = goertzel(hi, 14400, 33600, f0);
    const double g2lo = goertzel(lo, 14400, 33600, 2.0 * f0);
    const double g2hi = goertzel(hi, 14400, 33600, 2.0 * f0);
    CHECK(g2hi > 10.0 * g2lo);
    CHECK(g2hi > g1hi);  // crossfade complete: 2nd-harmonic pipe dominates
    CHECK(std::fabs(estFreq(hi, 14400, 9600) - 2.0 * f0) < 0.03 * 2.0 * f0);
    CHECK(peakAbs(hi) < 2.0);
}

TEST(flute_noise_adds_broadband) {
    auto setup = [](double nz) {
        return [nz](FluteModule& m) {
            m.setParam(2, nz);  // NOISE (0..1 range, norm == value)
            m.setParam(6, 0.0); // VIB AMT off: isolate breath noise
        };
    };
    const auto quiet = renderFlute(60, 1, setup(0.0));
    const auto noisy = renderFlute(60, 1, setup(1.0));
    CHECK(allFinite(quiet));
    CHECK(allFinite(noisy));
    CHECK(rmsWindow(quiet, 24000, 48000) > 0.05);  // both still sound
    CHECK(rmsWindow(noisy, 24000, 48000) > 0.05);
    CHECK(hfRatio(noisy, 24000, 48000) > 1.8 * hfRatio(quiet, 24000, 48000));
}

TEST(flute_cutoff_attenuates_and_release_decays) {
    // Page B CUTOFF: 200 Hz vs 18 kHz -- high frequencies attenuated cleanly.
    const auto dark = renderFlute(60, 1, [](FluteModule& m) {
        const ParamSpec* ps = m.params();
        m.setParam(12, valueToNorm(ps[12], 200.0));
    });
    const auto bright = renderFlute(60, 1, nullptr);
    CHECK(allFinite(dark));
    CHECK(hfRatio(dark, 24000, 48000) < 0.45 * hfRatio(bright, 24000, 48000));

    // WIDTH == 0: centered mono -- L and R bit-identical (equal pipe taps,
    // diffuser blend fully dry).
    {
        std::vector<float> R;
        const auto L = renderFlute(60, 1, [](FluteModule& m) { m.setParam(14, 0.0); }, -1.0, &R);
        CHECK(R.size() == L.size());
        bool identical = R.size() == L.size();
        for (size_t i = 0; identical && i < L.size(); ++i)
            if (L[i] != R[i]) identical = false;
        CHECK(identical);
        CHECK(rmsWindow(L, 24000, 48000) > 0.05);
    }

    // Extreme settings (BREATH=1, STEAM=1, NOISE=1, DAMPING=0): bounded
    // while gated, then NoteOff decays back to silence, no NaNs/runaway.
    const auto ext = renderFlute(60, 6,
                                 [](FluteModule& m) {
                                     m.setParam(0, 1.0);  // BREATH
                                     m.setParam(1, 1.0);  // STEAM
                                     m.setParam(2, 1.0);  // NOISE
                                     m.setParam(4, 0.0);  // DAMPING
                                 },
                                 0.5 /* note off at 0.5 s */);
    CHECK(allFinite(ext));
    CHECK(peakAbs(ext) < 2.0);
    const double sustain = rmsWindow(ext, 19200, 24000);
    CHECK(sustain > 0.05);
    const double tail = rmsWindow(ext, 48000 * 5 + 24000, 48000 * 6);
    CHECK(tail < 0.01 * sustain);
    CHECK(tail < 1e-4);
}

TEST(flute_vibrato_audible) {
    // VIB RATE=6 Hz, VIB AMT=1 (+/-60 cents pitch + breath-pressure AM,
    // 80 ms fade-in) vs VIB AMT=0: measurable periodic pitch wander and
    // amplitude modulation.
    auto renderVib = [](double amt) {
        FluteModule m;
        m.prepare(48000.0, 256);
        const ParamSpec* ps = m.params();
        m.setParam(6, amt);
        m.setParam(5, valueToNorm(ps[5], 6.0));
        std::vector<float> L, R;
        renderSched(m, {{0, true, 60}}, 96000, L, R);
        return L;
    };
    auto pitchRangePct = [](const std::vector<float>& v) {
        double mn = 1e9, mx = 0.0;
        for (int a = 24000; a + 7200 < static_cast<int>(v.size()); a += 7200) {
            const double f = estFreq(v, a, 4800);
            if (f > 0.0) {
                mn = std::min(mn, f);
                mx = std::max(mx, f);
            }
        }
        return mx > 0.0 ? 100.0 * (mx - mn) / midiHz(60) : 0.0;
    };
    const auto off = renderVib(0.0);
    const auto on = renderVib(1.0);
    CHECK(allFinite(on));
    CHECK(rmsWindow(on, 24000, 96000) > 0.05);
    CHECK(pitchRangePct(on) > 1.5);          // measured ~3.3% peak-peak wander
    CHECK(pitchRangePct(off) < 0.5);         // steady without vibrato
    CHECK(rmsModDepth(on, 24000, 96000) > 1.3 * rmsModDepth(off, 24000, 96000));
}

TEST(flute_width_balance) {
    // WIDTH=0.8: symmetric Mid/Side diffusion -- wide (L != R) with
    // tightly balanced RMS (orthogonalised side, zero Haas panning bias).
    FluteModule m;
    m.prepare(48000.0, 256);
    m.setParam(14, 0.8);
    std::vector<float> L, R;
    renderSched(m, {{0, true, 60}}, 48000, L, R);
    CHECK(allFinite(L));
    CHECK(allFinite(R));
    double mx = 0.0;
    for (size_t i = 0; i < L.size(); ++i)
        mx = std::max(mx, static_cast<double>(std::fabs(L[i] - R[i])));
    CHECK(mx > 1e-3);  // decorrelated
    const double rl = rmsWindow(L, 12000, 48000);
    const double rr = rmsWindow(R, 12000, 48000);
    CHECK(rr > 0.0);
    const double ratio = rl / rr;
    CHECK(ratio > 0.90 && ratio < 1.10);  // measured ~1.00
}

TEST(flute_root_survives_melody) {
    // Held root (36) + rapid melody line: allocVoice must never steal the
    // bass/root voice, so f0(36) energy survives the whole sequence.
    {
        FluteModule m;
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
        const int a = 24000 + 6 * 7200 + 12000;  // 0.25 s after last melody off
        CHECK(goertzel(L, a, a + 24000, midiHz(36)) > 1e5);
        CHECK(rmsWindow(L, a, a + 24000) > 0.05);
    }
    // Stress: all 8 voices held (36..67), then a new melody note (72) must
    // steal a non-bass voice -- note 36 keeps sounding cleanly afterwards.
    {
        FluteModule m;
        m.prepare(48000.0, 256);
        std::vector<SchedEv> evs;
        for (int n : {36, 41, 48, 53, 57, 60, 64, 67}) evs.push_back({0, true, n});
        evs.push_back({24000, true, 72});
        std::vector<float> L, R;
        renderSched(m, evs, 96000, L, R);
        CHECK(allFinite(L));
        CHECK(goertzel(L, 48000, 96000, midiHz(36)) > 1e6);
        CHECK(goertzel(L, 48000, 96000, midiHz(72)) > 1e5);
    }
}
