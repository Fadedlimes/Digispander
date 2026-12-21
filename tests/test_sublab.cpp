#include "test_util.h"

#include <cmath>
#include <functional>
#include <vector>

#include "SublabModule.h"
#include "ParameterMap.h"

using namespace expander;

namespace {

struct SchedEv {
    int at;
    bool on;
    int note;
};

void renderSched(SublabModule& m, const std::vector<SchedEv>& evs, int totalSamples,
                 std::vector<float>& L, std::vector<float>& R, int velocity = 100) {
    L.assign(static_cast<size_t>(totalSamples), 0.0f);
    R.assign(static_cast<size_t>(totalSamples), 0.0f);
    std::vector<float> in(256, 0.0f);
    size_t ei = 0;
    for (int off = 0; off < totalSamples; off += 256) {
        const int c = std::min(256, totalSamples - off);
        MidiEvent buf[16];
        int cnt = 0;
        while (ei < evs.size() && evs[ei].at < off + c && cnt < 16) {
            MidiEvent& e = buf[cnt++];
            e.type = evs[ei].on ? MidiEvent::NoteOn : MidiEvent::NoteOff;
            e.channel = 0;
            e.a = evs[ei].note;
            e.b = evs[ei].on ? velocity : 0;
            e.sampleOffset = 0;
            e.value = 0.0;
            ++ei;
        }
        m.process(buf, cnt, in.data(), in.data(), L.data() + off, R.data() + off, c);
    }
}

std::vector<float> renderNote(int note, int seconds,
                              const std::function<void(SublabModule&)>& setup,
                              double noteOffSec = -1.0, std::vector<float>* rout = nullptr,
                              int velocity = 100) {
    SublabModule m;
    m.prepare(48000.0, 256);
    if (setup) setup(m);
    std::vector<SchedEv> evs = {{0, true, note}};
    if (noteOffSec >= 0.0) evs.push_back({static_cast<int>(noteOffSec * 48000.0), false, note});
    std::vector<float> L, R;
    renderSched(m, evs, seconds * 48000, L, R, velocity);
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

// Dominant frequency via Goertzel peak search in [f0*0.9, f0*1.1].
double estFreq(const std::vector<float>& v, int a, int b, double f0) {
    double best = -1.0, bestF = f0;
    for (double f = f0 * 0.9; f <= f0 * 1.1; f *= 1.005) {
        const double g = goertzel(v, a, b, f);
        if (g > best) { best = g; bestF = f; }
    }
    return bestF;
}

}  // namespace

TEST(sublab_param_table) {
    SublabModule m;
    CHECK(std::string(m.id()) == "sublab");
    CHECK(m.numParams() == 16);
    CHECK(m.numConfigParams() == 0);
    const ParamSpec* ps = m.params();
    // Page A (CCs 16-23)
    CHECK(std::string(ps[0].name) == "SUB LVL");  CHECK(ps[0].cc == 16);
    CHECK(ps[0].min == 0.0 && ps[0].max == 1.0 && ps[0].def == 0.75);
    CHECK(std::string(ps[1].name) == "SHAPE");    CHECK(ps[1].cc == 17);
    CHECK(ps[1].min == 0.0 && ps[1].max == 1.0 && ps[1].def == 0.0);
    CHECK(std::string(ps[2].name) == "FOLD");     CHECK(ps[2].cc == 18);
    CHECK(ps[2].min == 0.0 && ps[2].max == 1.0 && ps[2].def == 0.0);
    CHECK(std::string(ps[3].name) == "DRIVE");    CHECK(ps[3].cc == 19);
    CHECK(ps[3].min == 0.0 && ps[3].max == 1.0 && ps[3].def == 0.0);
    CHECK(std::string(ps[4].name) == "PUNCH");    CHECK(ps[4].cc == 20);
    CHECK(ps[4].min == 0.0 && ps[4].max == 24.0 && ps[4].def == 7.0);
    CHECK(std::string(ps[5].name) == "PUNCH T");  CHECK(ps[5].cc == 21);
    CHECK(ps[5].min == 2.0 && ps[5].max == 120.0 && ps[5].def == 18.0);
    CHECK(std::string(ps[6].name) == "GLIDE");    CHECK(ps[6].cc == 22);
    CHECK(ps[6].min == 0.0 && ps[6].max == 500.0 && ps[6].def == 0.0);
    CHECK(std::string(ps[7].name) == "OCTAVE");   CHECK(ps[7].cc == 23);
    CHECK(ps[7].min == -2.0 && ps[7].max == 2.0 && ps[7].def == 0.0);
    // Page B (CCs 78-85) preserving melodic ATK/DEC/SUS/REL + ...
    CHECK(std::string(ps[8].name) == "ATK");      CHECK(ps[8].cc == 78);
    CHECK(ps[8].min == 0.5 && ps[8].max == 500.0 && ps[8].def == 2.5);
    CHECK(std::string(ps[9].name) == "DEC");      CHECK(ps[9].cc == 79);
    CHECK(ps[9].min == 10.0 && ps[9].max == 3000.0 && ps[9].def == 320.0);
    CHECK(std::string(ps[10].name) == "SUS");     CHECK(ps[10].cc == 80);
    CHECK(ps[10].min == 0.0 && ps[10].max == 100.0 && ps[10].def == 80.0);
    CHECK(std::string(ps[11].name) == "REL");     CHECK(ps[11].cc == 81);
    CHECK(ps[11].min == 5.0 && ps[11].max == 2000.0 && ps[11].def == 65.0);
    CHECK(std::string(ps[12].name) == "CUTOFF");  CHECK(ps[12].cc == 82);
    CHECK(ps[12].min == 40.0 && ps[12].max == 18000.0 && ps[12].def == 2400.0);
    CHECK(std::string(ps[13].name) == "RESO");    CHECK(ps[13].cc == 83);
    CHECK(ps[13].min == 0.5 && ps[13].max == 8.5 && ps[13].def == 1.2);
    CHECK(std::string(ps[14].name) == "WIDTH");   CHECK(ps[14].cc == 84);
    CHECK(ps[14].min == 0.0 && ps[14].max == 1.0 && ps[14].def == 0.25);
    CHECK(std::string(ps[15].name) == "VOL");     CHECK(ps[15].cc == 85);
    CHECK(ps[15].min == -60.0 && ps[15].max == 0.0 && ps[15].def == -3.0);
}

TEST(sublab_pitch_accuracy) {
    for (int note : {36, 48, 60, 72}) {
        const auto L = renderNote(note, 1, [](SublabModule& m) {
            m.setParam(1, 0.0);  // SHAPE = 0 (pure sine)
            m.setParam(2, 0.0);  // FOLD = 0
            m.setParam(3, 0.0);  // DRIVE = 0
            m.setParam(14, 0.0); // WIDTH = 0 (disable width for clean pitch test)
        });
        CHECK(allFinite(L));
        CHECK(rmsWindow(L, 0, 256) > 1e-4);
        CHECK(rmsWindow(L, 24000, 48000) > 0.01);
        CHECK(peakAbs(L) < 0.90);
        const double f0 = midiHz(note);
        const double est = estFreq(L, 14400, 48000, f0);
        const double err = std::fabs(est - f0);
        const double relErr = err / f0;
        printf("PITCH TEST note=%d f0=%.2f est=%.2f err=%.4f rel=%.4f%%\n", 
               note, f0, est, err, relErr*100);
        fprintf(stderr, "PITCH TEST note=%d f0=%.2f est=%.2f err=%.4f rel=%.4f%%\n", 
               note, f0, est, err, relErr*100);
        CHECK(std::fabs(est - f0) < 0.03 * f0);
    }
}

TEST(sublab_velocity_scaling) {
    double prevRms = -1.0;
    for (int vel : {32, 80, 120}) {
        const auto L = renderNote(60, 1, nullptr, -1.0, nullptr, vel);
        CHECK(allFinite(L));
        CHECK(peakAbs(L) < 0.90);
        const double r = rmsWindow(L, 24000, 48000);
        if (prevRms >= 0.0) CHECK(r > prevRms * 1.1);
        prevRms = r;
    }
}

TEST(sublab_mono_sub_invariant) {
    auto renderWidth = [&](double width, std::vector<float>* rout = nullptr) {
        return renderNote(36, 1, [&](SublabModule& m) {
            m.setParam(14, valueToNorm(m.params()[14], width));
        }, -1.0, rout);
    };
    std::vector<float> w1R;
    const auto w1 = renderWidth(1.0, &w1R);
    CHECK(allFinite(w1));
    CHECK(allFinite(w1R));
    CHECK(rmsWindow(w1, 24000, 48000) > 0.01);
    CHECK(rmsWindow(w1R, 24000, 48000) > 0.01);

    // Low-pass < 90 Hz on both channels (4th-order Biquad LPF, Q=0.707), then
    // side (L-R) energy should be ~0 because the sub band is 100% mono even at
    // WIDTH=1.0. The steeper 4th-order measurement filter keeps >250 Hz stereo
    // upper harmonics from leaking past the test's own filter.
    Biquad lpL1, lpL2, lpR1, lpR2;
    lpL1.setLowpass(48000.0, 90.0, 0.707);
    lpL2.setLowpass(48000.0, 90.0, 0.707);
    lpR1.setLowpass(48000.0, 90.0, 0.707);
    lpR2.setLowpass(48000.0, 90.0, 0.707);
    double sideS = 0.0, midS = 0.0;
    int n = 0;
    for (int i = 14400; i < 48000 && i < static_cast<int>(w1.size()); ++i) {
        const double ll = lpL2.process(lpL1.process(static_cast<double>(w1[static_cast<size_t>(i)])));
        const double rr = lpR2.process(lpR1.process(static_cast<double>(w1R[static_cast<size_t>(i)])));
        const double side = ll - rr;
        const double mid = 0.5 * (ll + rr);
        sideS += side * side;
        midS += mid * mid;
        ++n;
    }
    const double sideRms = n ? std::sqrt(sideS / n) : 0.0;
    const double midRms = n ? std::sqrt(midS / n) : 0.0;
    printf("MONO SUB: midRms=%.6f sideRms=%.6f ratio=%.6f threshold=%.6f\n",
           midRms, sideRms, sideRms/midRms, 0.05);
    fprintf(stderr, "MONO SUB: midRms=%.6f sideRms=%.6f ratio=%.6f threshold=%.6f\n",
            midRms, sideRms, sideRms/midRms, 0.05);
    CHECK(midRms > 1e-4);
    CHECK(sideRms < 0.05 * midRms);

    // Upper harmonics (>200 Hz) retain width at WIDTH=1.0 (L != R).
    double diffMax = 0.0;
    for (size_t i = 0; i < w1.size(); ++i)
        diffMax = std::max(diffMax, static_cast<double>(std::fabs(w1[static_cast<size_t>(i)] - w1R[static_cast<size_t>(i)])));
    printf("MONO SUB: diffMax=%.6f\n", diffMax);
    fprintf(stderr, "MONO SUB: diffMax=%.6f\n", diffMax);
    CHECK(diffMax > 1e-3);
}

TEST(sublab_punch_transient) {
    const double f0 = midiHz(60);
    auto renderPunch = [&](double punch) {
        return renderNote(60, 1, [&](SublabModule& m) {
            m.setParam(4, valueToNorm(m.params()[4], punch));
            m.setParam(5, valueToNorm(m.params()[5], 120.0));
        });
    };
    const auto p0 = renderPunch(0.0);
    const auto p24 = renderPunch(24.0);
    CHECK(allFinite(p0));
    CHECK(allFinite(p24));
    CHECK(peakAbs(p24) < 2.0);
    // With PUNCH=24 the initial pitch is ~2 octaves up; early energy concentrates
    // near 4*f0, sustained body near f0.
    const double early4f0 = goertzel(p24, 0, 256, 4.0 * f0);
    const double earlyF0  = goertzel(p24, 0, 256, f0);
    const double lateF0   = goertzel(p24, 40000, 48000, f0);
    printf("PUNCH TRANSIENT: early4f0=%.6f earlyF0=%.6f ratio=%.4f lateF0=%.6f ratio2=%.4f\n",
           early4f0, earlyF0, early4f0/earlyF0, lateF0, lateF0/earlyF0);
    fprintf(stderr, "PUNCH TRANSIENT: early4f0=%.6f earlyF0=%.6f ratio=%.4f lateF0=%.6f ratio2=%.4f\n",
            early4f0, earlyF0, early4f0/earlyF0, lateF0, lateF0/earlyF0);
    CHECK(early4f0 > earlyF0 * 1.5);
    CHECK(lateF0 > earlyF0 * 2.0);
}

TEST(sublab_glide_release) {
    // Legato transition 36 -> 60 with GLIDE=500 ms: smooth slide, no glitch.
    {
        std::vector<float> L, R;
        SublabModule m;
        m.prepare(48000.0, 256);
        m.setParam(6, valueToNorm(m.params()[6], 500.0));  // GLIDE
        std::vector<SchedEv> evs = {{0, true, 36}, {24000, true, 60}};
        renderSched(m, evs, 96000, L, R);
        CHECK(allFinite(L));
        CHECK(peakAbs(L) < 2.0);
        // During the glide window (24000..48000) the frequency moves from f(36) to f(60).
        const double f36 = midiHz(36), f60 = midiHz(60);
        const double geo = std::sqrt(f36 * f60);
        const double midFreq = estFreq(L, 30000, 42000, geo);
        CHECK(midFreq > f36 * 1.4 && midFreq < f60 * 0.85);
    }
    // Note-off decays cleanly to silence.
    {
        const auto L = renderNote(60, 1, nullptr, 0.5);
        CHECK(allFinite(L));
        const double tailRms = rmsWindow(L, 43000, 48000);
        CHECK(tailRms < 1e-3);
    }
}

TEST(sublab_vol_silence) {
    const auto L = renderNote(60, 1, [](SublabModule& m) {
        m.setParam(15, valueToNorm(m.params()[15], -60.0));
    });
    CHECK(allFinite(L));
    CHECK(peakAbs(L) < 1e-4);  // VOL=-60 dB -> near-silence
}

TEST(sublab_retrigger_during_release) {
    // Note 1 -> NoteOff -> trigger Note 2 mid-release: Note 2 MUST reach
    // full sustain amplitude (never drop/fade out).
    std::vector<float> L, R;
    SublabModule m;
    m.prepare(48000.0, 256);
    m.setParam(11, valueToNorm(m.params()[11], 500.0)); // REL=500 ms
    std::vector<SchedEv> evs = {
        {0, true, 36},
        {static_cast<int>(0.25 * 48000.0), false, 36},  // NoteOff 1 mid-release
        {static_cast<int>(0.50 * 48000.0), true, 60},   // Note 2 mid-release
    };
    renderSched(m, evs, 96000, L, R);
    CHECK(allFinite(L));
    CHECK(peakAbs(L) < 0.90);
    // Note 2 (60) should reach full sustain amplitude after its attack.
    const double sustainRms = rmsWindow(L, static_cast<int>(0.70 * 48000.0), static_cast<int>(0.90 * 48000.0));
    CHECK(sustainRms > 0.05);
}

TEST(sublab_overlap_held_note) {
    // Overlap Note 1 -> Note 2 -> NoteOff(Note 1): Note 2 MUST remain active
    // and sustained (last-note priority mono, do NOT release).
    std::vector<float> L, R;
    SublabModule m;
    m.prepare(48000.0, 256);
    m.setParam(11, valueToNorm(m.params()[11], 500.0)); // REL=500 ms
    std::vector<SchedEv> evs = {
        {0, true, 36},
        {static_cast<int>(0.25 * 48000.0), true, 60},   // Overlap note 2
        {static_cast<int>(0.50 * 48000.0), false, 36},  // Release note 1
    };
    renderSched(m, evs, 96000, L, R);
    CHECK(allFinite(L));
    CHECK(peakAbs(L) < 0.90);
    // Note 2 (60) should remain active and sustained after note 1 is released.
    const double sustainRms = rmsWindow(L, static_cast<int>(0.70 * 48000.0), static_cast<int>(0.90 * 48000.0));
    CHECK(sustainRms > 0.05);
}

TEST(sublab_fold_level_stability) {
    // Steady-state RMS across FOLD sweep must not swing > ~2.6 dB
    // (max/min < 1.35) at both SHAPE=0.0 (pure sub) and SHAPE=0.25,
    // on notes 24 (C1) and 36 (C2). peakAbs < 0.55 at default VOL=-3 dB.
    for (int note : {36, 24}) {
        for (double shape : {0.0, 0.25}) {
            double rmsVals[6] = {0.0};
            int foldIdx = 0;
            for (double fold : {0.0, 0.2, 0.4, 0.6, 0.8, 1.0}) {
                const auto L = renderNote(note, 1, [&](SublabModule& m) {
                    m.setParam(1, valueToNorm(m.params()[1], shape));  // SHAPE
                    m.setParam(2, valueToNorm(m.params()[2], fold));   // FOLD
                    m.setParam(3, 0.0);                                // DRIVE = 0
                    m.setParam(14, 0.0);                               // WIDTH = 0
                });
                CHECK(allFinite(L));
                CHECK(peakAbs(L) < 0.55);
                rmsVals[foldIdx++] = rmsWindow(L, 24000, 48000);
                printf("FOLD STABILITY note=%d shape=%.2f fold=%.1f rms=%.6f\n",
                       note, shape, fold, rmsVals[foldIdx - 1]);
                fprintf(stderr, "FOLD STABILITY note=%d shape=%.2f fold=%.1f rms=%.6f\n",
                        note, shape, fold, rmsVals[foldIdx - 1]);
            }
            double minR = rmsVals[0], maxR = rmsVals[0];
            for (int i = 1; i < 6; ++i) {
                if (rmsVals[i] < minR) minR = rmsVals[i];
                if (rmsVals[i] > maxR) maxR = rmsVals[i];
            }
            printf("FOLD STABILITY note=%d shape=%.2f minRms=%.6f maxRms=%.6f ratio=%.6f threshold=1.35\n",
                   note, shape, minR, maxR, maxR / minR);
            fprintf(stderr, "FOLD STABILITY note=%d shape=%.2f minRms=%.6f maxRms=%.6f ratio=%.6f threshold=1.35\n",
                    note, shape, minR, maxR, maxR / minR);
            CHECK(minR > 1e-4);
            CHECK(maxR / minR < 1.35);
        }
    }
}

TEST(sublab_no_nan_denorm_extremes) {
    // Sweep parameter extremes: every combination must stay finite & bounded.
    for (int sub : {0, 1})
        for (int fold : {0, 1})
            for (int drive : {0, 1})
                for (int punch : {0, 1})
                    for (int glide : {0, 1})
                        for (int reso : {0, 1})
                            for (int width : {0, 1}) {
                                const auto L = renderNote(60, 1, [&](SublabModule& m) {
                                    const ParamSpec* ps = m.params();
                                    (void)ps;
                                    m.setParam(0, sub);
                                    m.setParam(2, fold);
                                    m.setParam(3, drive);
                                    m.setParam(4, punch);
                                    m.setParam(6, glide);
                                    m.setParam(13, reso);
                                    m.setParam(14, width);
                                    // also hammer cutoff & env extremes
                                    m.setParam(12, 0.0);   // CUTOFF min 40 Hz
                                    m.setParam(12, 1.0);   // CUTOFF max 18 kHz
                                    m.setParam(8, 0.0);    // ATK min
                                    m.setParam(8, 1.0);    // ATK max
                                    m.setParam(11, 1.0);   // REL max
                                });
                                CHECK(allFinite(L));
                                CHECK(peakAbs(L) < 5.0);
                            }
}

TEST(sublab_width_symmetry) {
    // At WIDTH=1.0, L and R RMS must be within ~1 dB (no hard L/R panning bias),
    // and L+R mono sum must retain energy (no hollowing out).
    std::vector<float> L, R;
    SublabModule m;
    m.prepare(48000.0, 256);
    m.setParam(14, 1.0);  // WIDTH=1.0
    std::vector<SchedEv> evs = {{0, true, 60}, {24000, true, 72}};
    std::vector<float> Lout, Rout;
    renderSched(m, evs, 96000, Lout, Rout);
    CHECK(allFinite(Lout));
    CHECK(allFinite(Rout));
    CHECK(peakAbs(Lout) < 0.90);
    CHECK(peakAbs(Rout) < 0.90);
    const double rmsL = rmsWindow(Lout, 0, 96000);
    const double rmsR = rmsWindow(Rout, 0, 96000);
    const double ratioLR = rmsL / rmsR;
    printf("WIDTH SYM: rmsL=%.6f rmsR=%.6f ratio=%.6f threshold=0.89..1.12\n",
           rmsL, rmsR, ratioLR);
    fprintf(stderr, "WIDTH SYM: rmsL=%.6f rmsR=%.6f ratio=%.6f threshold=0.89..1.12\n",
            rmsL, rmsR, ratioLR);
    CHECK(ratioLR > 0.89 && ratioLR < 1.12);
    // L+R mono sum should not hollow out; sum RMS ~ sqrt(2)*avg for uncorrelated
    std::vector<float> sum(Lout.size());
    for (size_t i = 0; i < Lout.size(); ++i) sum[i] = Lout[i] + Rout[i];
    const double rmsSum = rmsWindow(sum, 0, sum.size());
    printf("WIDTH SYM: rmsSum=%.6f expected>%.6f\n", 
           rmsSum, 0.5 * std::sqrt(2.0) * (rmsL + rmsR));
    fprintf(stderr, "WIDTH SYM: rmsSum=%.6f expected>%.6f\n",
            rmsSum, 0.5 * std::sqrt(2.0) * (rmsL + rmsR));
    CHECK(rmsSum > 0.5 * std::sqrt(2.0) * (rmsL + rmsR)); // no hollowing
}
