#include "test_util.h"

#include <cmath>
#include <vector>

#include "AudioEngine.h"
#include "Delay.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"
#include "Reverb.h"
#include "StereoWidener.h"
#include "TrackInsert.h"

using namespace expander;

namespace {
std::vector<float> impulseBuf(int n) {
    std::vector<float> b(static_cast<size_t>(n), 0.0f);
    b[0] = 1.0f;
    return b;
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
// Derivative-energy / energy over a window: a simple brightness measure
// (late, quiet repeats emphasise the feedback-loop filtering).
double hfRatio(const std::vector<float>& v, int a, int b) {
    double hf = 0.0, tot = 0.0;
    for (int i = std::max(1, a); i < b && i < static_cast<int>(v.size()); ++i) {
        const double d = static_cast<double>(v[static_cast<size_t>(i)] - v[static_cast<size_t>(i - 1)]);
        hf += d * d;
        tot += static_cast<double>(v[static_cast<size_t>(i)]) * v[static_cast<size_t>(i)];
    }
    return tot > 0.0 ? hf / tot : 0.0;
}
template <typename Fn>
void processBlocked(float* L, float* R, int n, Fn&& fn) {
    for (int off = 0; off < n; off += 512) {
        const int c = std::min(512, n - off);
        fn(L + off, R + off, c);
    }
}
}  // namespace

TEST(reverb_types_impulse_tail_bounded) {
    const int N = 96000;  // 2 s @ 48 kHz
    for (int t = 0; t < 3; ++t) {
        Reverb r;
        r.prepare(48000.0);
        r.setType(t);
        CHECK(r.type() == t);
        // Worst case: max size + max decay must stay bounded and decay.
        r.setSize(1.0);
        r.setDecay(1.0);
        r.setDamping(0.4);
        r.setMix(0.8);
        auto L = impulseBuf(N);
        auto R = impulseBuf(N);
        processBlocked(L.data(), R.data(), N,
                           [&](float* l, float* rr, int c) { r.process(l, rr, c); });
        CHECK(allFinite(L));
        CHECK(allFinite(R));
        CHECK(peakAbs(L) < 2.0);
        CHECK(peakAbs(R) < 2.0);
        // Non-zero stereo tail shortly after the impulse...
        CHECK(rmsWindow(L, 4800, 24000) > 0.002);
        CHECK(rmsWindow(R, 4800, 24000) > 0.002);
        // ...that decays: late tail well below the early tail.
        CHECK(rmsWindow(L, 72000, 96000) < 0.5 * rmsWindow(L, 4800, 24000));
        CHECK(rmsWindow(R, 72000, 96000) < 0.5 * rmsWindow(R, 4800, 24000));
    }
    // Type clamping.
    Reverb r;
    r.prepare(48000.0);
    r.setType(99);
    CHECK(r.type() == 2);
    r.setType(-5);
    CHECK(r.type() == 0);
}

TEST(delay_types_decay_and_darkening) {
    const int N = 96000;
    double hfClean = 0.0;
    for (int t = 0; t < 3; ++t) {
        Delay d;
        d.prepare(48000.0, 512);
        d.setType(t);
        CHECK(d.type() == t);
        d.setTempo(120.0);
        d.setDivision(0.25);  // 6000 samples @ 48 kHz
        d.setFeedback(0.95);  // high feedback: must still decay
        d.setDamping(0.6);
        d.setMix(1.0);
        d.setPingPong(false);
        auto L = impulseBuf(N);
        auto R = impulseBuf(N);
        processBlocked(L.data(), R.data(), N,
                           [&](float* l, float* rr, int c) { d.process(l, rr, c); });
        CHECK(allFinite(L));
        CHECK(allFinite(R));
        CHECK(peakAbs(L) < 2.0);
        // Repeats exist (first repeat lands at ~6000 samples)...
        CHECK(rmsWindow(L, 6000, 12000) > 0.001);
        // ...and decay despite fb=0.95.
        CHECK(rmsWindow(L, 72000, 96000) < rmsWindow(L, 0, 12000));
        // Late-repeat brightness: Tape/BBD must be measurably darker than
        // Clean (extra loop low-passing dominates once repeats are quiet).
        const double hf = hfRatio(L, 24000, 84000);
        if (t == 0) {
            hfClean = hf;
            CHECK(hfClean > 0.0);
        } else if (t == 1) {
            CHECK(hf < 0.5 * hfClean);  // Tape: HP+LP+saturation loop
        } else {
            CHECK(hf < 0.7 * hfClean);  // BBD: double-pole loop + grit
        }
    }
    Delay d;
    d.setType(42);
    CHECK(d.type() == 2);
    d.setType(-1);
    CHECK(d.type() == 0);
}

TEST(trackinsert_types_bypass_crush_fold) {
    // amount == 0 must be transparent for every type.
    for (int t = 0; t < 3; ++t) {
        TrackInsert ti;
        ti.prepare(48000.0);
        ti.setType(t);
        ti.setAmount(0.0);
        std::vector<float> L(512), R(512);
        for (int i = 0; i < 512; ++i) {
            L[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.1f);
            R[static_cast<size_t>(i)] = -L[static_cast<size_t>(i)];
        }
        const std::vector<float> L0 = L, R0 = R;
        ti.process(L.data(), R.data(), 512);
        for (int i = 0; i < 512; ++i) CHECK_NEAR(L[static_cast<size_t>(i)], L0[static_cast<size_t>(i)], 1e-7);
        for (int i = 0; i < 512; ++i) CHECK_NEAR(R[static_cast<size_t>(i)], R0[static_cast<size_t>(i)], 1e-7);
    }

    // SAT smoke: amount > 0 audibly shapes a constant signal.
    {
        TrackInsert ti;
        ti.prepare(48000.0);
        ti.setType(0);
        ti.setAmount(0.5);
        std::vector<float> L(64, 0.5f), R(64, 0.5f);
        ti.process(L.data(), R.data(), 64);
        bool changed = false;
        for (float x : L) changed = changed || std::fabs(x - 0.5f) > 1e-3f;
        CHECK(changed);
    }

    // CRUSH at amount=1: smooth sample-and-hold -> most consecutive sample
    // pairs identical (stepped holds), finite output.
    {
        TrackInsert ti;
        ti.prepare(48000.0);
        ti.setType(1);
        ti.setAmount(1.0);
        const int M = 4800;
        std::vector<float> L(static_cast<size_t>(M)), R(static_cast<size_t>(M));
        for (int i = 0; i < M; ++i) {
            const float v = 0.8f * std::sin(i * 0.05f);
            L[static_cast<size_t>(i)] = v;
            R[static_cast<size_t>(i)] = v;
        }
        ti.process(L.data(), R.data(), M);
        CHECK(allFinite(L));
        int held = 0;
        for (int i = 1; i < M; ++i)
            if (L[static_cast<size_t>(i)] == L[static_cast<size_t>(i - 1)]) ++held;
        CHECK(held > static_cast<int>(0.8 * M));
    }

    // CRUSH silence deadzone: silent (and sub-deadzone tiny) input must
    // produce EXACT zero residual at every amount -- no quantized static.
    for (double amt : {0.01, 0.1, 0.25, 0.5, 0.75, 1.0}) {
        TrackInsert ti;
        ti.prepare(48000.0);
        ti.setType(1);  // CRUSH
        ti.setAmount(amt);
        std::vector<float> L(512, 0.0f), R(512, 0.0f);
        ti.process(L.data(), R.data(), 512);
        for (float x : L) CHECK(x == 0.0f);
        for (float x : R) CHECK(x == 0.0f);

        TrackInsert t2;
        t2.prepare(48000.0);
        t2.setType(1);
        t2.setAmount(amt);
        std::vector<float> L2(512, 5e-5f), R2(512, -5e-5f);  // below 1e-4 deadzone
        t2.process(L2.data(), R2.data(), 512);
        for (float x : L2) CHECK(x == 0.0f);
        for (float x : R2) CHECK(x == 0.0f);
    }
    // CRUSH loud-then-silent: hold must release to exact zero promptly.
    {
        TrackInsert ti;
        ti.prepare(48000.0);
        ti.setType(1);
        ti.setAmount(1.0);
        std::vector<float> L(1024, 0.4f), R(1024, 0.4f);
        for (int i = 512; i < 1024; ++i) { L[static_cast<size_t>(i)] = 0.0f; R[static_cast<size_t>(i)] = 0.0f; }
        ti.process(L.data(), R.data(), 1024);
        for (int i = 768; i < 1024; ++i) {
            CHECK(L[static_cast<size_t>(i)] == 0.0f);
            CHECK(R[static_cast<size_t>(i)] == 0.0f);
        }
    }

    // FOLD: sine wavefolder enriches harmonics cleanly, bounded peaks,
    // and silent input is exact zero at amount > 0.
    {
        auto renderFold = [](double amt) {
            TrackInsert ti;
            ti.prepare(48000.0);
            ti.setType(2);  // FOLD
            ti.setAmount(amt);
            std::vector<float> L(4800), R(4800);
            for (int i = 0; i < 4800; ++i) {
                const float v = 0.5f * std::sin(i * 0.05f);
                L[static_cast<size_t>(i)] = v;
                R[static_cast<size_t>(i)] = v;
            }
            ti.process(L.data(), R.data(), 4800);
            return L;
        };
        const auto dry = renderFold(0.0);   // transparent bypass
        const auto folded = renderFold(1.0);
        CHECK(allFinite(folded));
        CHECK(peakAbs(folded) < 1.2);
        CHECK(rmsWindow(folded, 0, 4800) > 0.05);
        // Harmonic enrichment: folding adds strong high-frequency content.
        CHECK(hfRatio(folded, 0, 4800) > 3.0 * hfRatio(dry, 0, 4800));

        TrackInsert ti;
        ti.prepare(48000.0);
        ti.setType(2);
        ti.setAmount(1.0);
        std::vector<float> ZL(256, 0.0f), ZR(256, 0.0f);
        ti.process(ZL.data(), ZR.data(), 256);
        for (float x : ZL) CHECK(x == 0.0f);
        for (float x : ZR) CHECK(x == 0.0f);
    }

    // Type clamping.
    TrackInsert ti;
    ti.setType(9);
    CHECK(ti.type() == TrackInsert::kNumTypes - 1);
    ti.setType(-2);
    CHECK(ti.type() == 0);
}

TEST(audioengine_track_synth_insert_isolation) {
    // External track 0 (CRUSH) and synth channel 0 must never share insert
    // state. With NO module on ch0 the synth loop skips its insert chain
    // entirely; with a silent module present it runs synthInsert on zeros.
    // If the two paths shared one TrackInsert, the silent synth passes
    // would refresh the shared CRUSH hold/counter between track blocks
    // and corrupt the track output. With split state the track render is
    // bit-identical either way.
    registerBuiltinModules();
    const int frames = 256;
    const int blocks = 4;
    auto run = [&](bool withModule, bool withNote, double amount = 1.0) {
        AudioEngine e;
        e.prepare(48000.0, frames);
        e.setCcPickup(false);
        e.setMidiRx(0);
        if (withModule) e.setModule(0, createModule("thump"));
        e.setTrackFxType(0, 1);        // CRUSH on track 0 (mirrored to both inserts)
        e.setTrackDrive(0, amount);    // amount 1: step 32, 3-bit
        std::vector<float> in(static_cast<size_t>(blocks) * 32 * frames, 0.0f);
        // Track 0 stereo inputs (DT2 default profile): ptrs[0], ptrs[1].
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < frames; ++i) {
                const float v = 0.5f * std::sin((b * frames + i) * 0.05f);
                in[(static_cast<size_t>(b) * 32 + 0) * frames + static_cast<size_t>(i)] = v;
                in[(static_cast<size_t>(b) * 32 + 1) * frames + static_cast<size_t>(i)] = v;
            }
        }
        std::vector<float> oL(static_cast<size_t>(blocks) * frames), oR(static_cast<size_t>(blocks) * frames);
        std::vector<float> uL(frames), uR(frames);
        for (int b = 0; b < blocks; ++b) {
            std::vector<float*> ptrs(32);
            for (int c = 0; c < 32; ++c)
                ptrs[static_cast<size_t>(c)] = in.data() + (static_cast<size_t>(b) * 32 + c) * frames;
            MidiEvent ev{};
            ev.type = MidiEvent::NoteOn;
            ev.channel = 0;
            ev.a = 36;
            ev.b = 100;
            ev.sampleOffset = 0;
            const MidiEvent* ep = (withNote && b == 0) ? &ev : nullptr;
            e.render(ptrs.data(), ep, ep ? 1 : 0, oL.data() + static_cast<size_t>(b) * frames,
                     oR.data() + static_cast<size_t>(b) * frames, uL.data(), uR.data(), frames);
        }
        return oL;
    };

    const auto noModule = run(false, false);
    const auto silentModule = run(true, false);
    // CRUSH is genuinely engaged on the track path (non-silent, and clearly
    // different from the same render with CRUSH amount = 0 bypass).
    CHECK(rmsWindow(noModule, 0, 1024) > 0.05);
    {
        const auto bypass = run(false, false, 0.0);
        double mx = 0.0;
        for (size_t i = 0; i < noModule.size(); ++i)
            mx = std::max(mx, static_cast<double>(std::fabs(noModule[i] - bypass[i])));
        CHECK(mx > 0.05);
    }
    // Bit-identical: the silent synth passes did not touch track state.
    for (size_t i = 0; i < noModule.size(); ++i) CHECK(silentModule[i] == noModule[i]);

    // Sanity: with an audible synth note the output DOES change (the synth
    // path really ran -- the equality above is not vacuous).
    const auto withNote = run(true, true);
    double mx = 0.0;
    for (size_t i = 0; i < noModule.size(); ++i)
        mx = std::max(mx, static_cast<double>(std::fabs(withNote[i] - noModule[i])));
    CHECK(mx > 1e-3);
}

TEST(delay_reverb_wetonly_mode) {
    // Delay wetOnly: mix=0 -> exact zero output; mix=1 -> pure wet
    {
        Delay d;
        d.prepare(48000.0, 512);
        d.setWetOnly(true);
        d.setTempo(120.0);
        d.setDivision(0.25);
        d.setFeedback(0.5);
        d.setMix(0.0);
        std::vector<float> L(512, 1.0f), R(512, 1.0f);
        d.process(L.data(), R.data(), 512);
        for (float x : L) CHECK(x == 0.0f);
        for (float x : R) CHECK(x == 0.0f);
    }
    {
        Delay d;
        d.prepare(48000.0, 512);
        d.setWetOnly(true);
        d.setTempo(120.0);
        d.setDivision(0.25);
        d.setFeedback(0.5);
        d.setMix(1.0);
        std::vector<float> L(9600, 0.0f), R(9600, 0.0f);
        L[0] = 1.0f; R[0] = 1.0f;  // impulse
        d.process(L.data(), R.data(), 9600);
        bool hasSignal = false;
        for (float x : L) if (std::fabs(x) > 1e-6) { hasSignal = true; break; }
        CHECK(hasSignal);  // wet signal present
    }
    // Delay insert mode (mix=0) preserves dry
    {
        Delay d;
        d.prepare(48000.0, 512);
        d.setWetOnly(false);
        d.setMix(0.0);
        std::vector<float> L(512, 0.5f), R(512, -0.5f);
        d.process(L.data(), R.data(), 512);
        for (int i = 0; i < 512; ++i) {
            CHECK_NEAR(L[i], 0.5f, 1e-6);
            CHECK_NEAR(R[i], -0.5f, 1e-6);
        }
    }

    // Reverb wetOnly: Hall/Spring/Plate
    for (int t = 0; t < 3; ++t) {
        Reverb r;
        r.prepare(48000.0);
        r.setWetOnly(true);
        r.setType(t);
        r.setSize(0.5);
        r.setDecay(0.5);
        r.setDamping(0.4);
        r.setMix(0.0);
        std::vector<float> L(512, 1.0f), R(512, 1.0f);
        r.process(L.data(), R.data(), 512);
        for (float x : L) CHECK(x == 0.0f);
        for (float x : R) CHECK(x == 0.0f);
    }
    // Reverb wetOnly mix=1.0 produces rich wet tail (Hall wet RMS much higher than old 0.25 scaling)
    {
        Reverb r;
        r.prepare(48000.0);
        r.setWetOnly(true);
        r.setType(0);  // Hall
        r.setSize(0.3);
        r.setDecay(0.5);
        r.setDamping(0.4);
        r.setMix(1.0);
        std::vector<float> L(9600, 0.0f), R(9600, 0.0f);
        L[0] = 1.0f; R[0] = 1.0f;
        r.process(L.data(), R.data(), 9600);
        double wetRms = rmsWindow(L, 4800, 9600);
        CHECK(wetRms > 0.001);  // non-silent wet tail (calibrated to match Plate loudness)
    }
}

TEST(audioengine_send_dry_preservation) {
    // trackSendDelay=0.5 with delayMix=0.0 must NOT boost dry level
    registerBuiltinModules();
    AudioEngine e;
    const int frames = 256;
    e.prepare(48000.0, frames);
    e.setCcPickup(false);
    e.setMidiRx(0);
    e.setTrackFxType(0, 1);  // CRUSH on track 0
    e.setTrackDrive(0, 1.0);
    e.setTrackSendDelay(0, 0.5);  // 50% send to delay
    e.setDelayMix(0.0);  // delayMix=0: wet return = 0
    std::vector<float> in(static_cast<size_t>(4) * 32 * frames, 0.0f);
    for (int i = 0; i < frames; ++i) {
        float v = 0.5f * std::sin(i * 0.05f);
        in[(0 * 32 + 0) * frames + i] = v;  // track 0 L
        in[(0 * 32 + 1) * frames + i] = v;  // track 0 R
    }
    std::vector<float> oL(frames), oR(frames), uL(frames), uR(frames);
    std::vector<float*> ptrs(32);
    for (int c = 0; c < 32; ++c) ptrs[static_cast<size_t>(c)] = in.data() + static_cast<size_t>(c) * frames;
    MidiEvent ev{}; ev.type = MidiEvent::NoteOff; ev.channel = 0; ev.a = 36; ev.b = 0; ev.sampleOffset = 0;
    e.render(ptrs.data(), &ev, 1, oL.data(), oR.data(), uL.data(), uR.data(), frames);
    double rmsSend = rmsWindow(oL, 0, frames);

    // Same render with trackSendDelay = 0.0 (no send)
    AudioEngine e2;
    e2.prepare(48000.0, frames);
    e2.setCcPickup(false);
    e2.setMidiRx(0);
    e2.setTrackFxType(0, 1);
    e2.setTrackDrive(0, 1.0);
    e2.setTrackSendDelay(0, 0.0);
    e2.setDelayMix(0.0);
    std::vector<float> oL2(frames), oR2(frames), uL2(frames), uR2(frames);
    e2.render(ptrs.data(), &ev, 1, oL2.data(), oR2.data(), uL2.data(), uR2.data(), frames);
    double rmsNoSend = rmsWindow(oL2, 0, frames);

    // Dry level must be identical (send returns zero when mix=0)
    CHECK_NEAR(rmsSend, rmsNoSend, 1e-4);
}

// ---- StereoWidener: width=0 is bit-identical; width=1 stereo above 220 Hz, mono below ----
TEST(stereowidener_width_scaling) {
    StereoWidener sw;
    sw.prepare(48000.0);

    // width=0.0: bit-identical pass-through
    {
        std::vector<float> L(4800), R(4800);
        for (int i = 0; i < 4800; ++i) {
            L[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.1f);
            R[static_cast<size_t>(i)] = 0.3f * std::sin(i * 0.13f);
        }
        const auto L0 = L, R0 = R;
        sw.process(L.data(), R.data(), L.data(), R.data(), 4800, 0.0);
        for (int i = 0; i < 4800; ++i) {
            CHECK_NEAR(L[static_cast<size_t>(i)], L0[static_cast<size_t>(i)], 1e-7);
            CHECK_NEAR(R[static_cast<size_t>(i)], R0[static_cast<size_t>(i)], 1e-7);
        }
    }

    // width=1.0 on 1000 Hz mono sine: finite stereo output with L != R
    {
        sw.reset();
        std::vector<float> L(9600), R(9600);
        for (int i = 0; i < 9600; ++i) {
            const float v = 0.5f * std::sin(i * 0.2f);  // ~1000 Hz @ 48 kHz
            L[static_cast<size_t>(i)] = v;
            R[static_cast<size_t>(i)] = v;
        }
        sw.process(L.data(), R.data(), L.data(), R.data(), 9600, 1.0);
        bool allFinite = true;
        for (float x : L) allFinite = allFinite && std::isfinite(x);
        for (float x : R) allFinite = allFinite && std::isfinite(x);
        CHECK(allFinite);
        bool differs = false;
        for (int i = 0; i < 9600; ++i) {
            if (std::fabs(L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)]) > 1e-4) { differs = true; break; }
        }
        CHECK(differs);  // stereo width should create L/R difference
    }

    // width=1.0 on 80 Hz mono sine: stays essentially mono (< 220 Hz LR4 crossover)
    {
        sw.reset();
        std::vector<float> L(9600), R(9600);
        for (int i = 0; i < 9600; ++i) {
            const float v = 0.5f * std::sin(i * 0.02f);  // ~80 Hz @ 48 kHz
            L[static_cast<size_t>(i)] = v;
            R[static_cast<size_t>(i)] = v;
        }
        sw.process(L.data(), R.data(), L.data(), R.data(), 9600, 1.0);
        double rmsSum = 0.0, rmsDiff = 0.0;
        for (int i = 0; i < 9600; ++i) {
            const double s = (L[static_cast<size_t>(i)] + R[static_cast<size_t>(i)]) * 0.5;
            const double d = (L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)]) * 0.5;
            rmsSum += s * s;
            rmsDiff += d * d;
        }
        rmsSum = std::sqrt(rmsSum / 9600.0);
        rmsDiff = std::sqrt(rmsDiff / 9600.0);
        CHECK(rmsSum > 0.01);  // signal present
        CHECK(rmsDiff < 0.02 * rmsSum);  // sub-220 Hz stays mono
    }
}

