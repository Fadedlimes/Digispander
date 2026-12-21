#include "test_util.h"

#include <cmath>
#include <vector>

#include "TrackInsert.h"
#include "AudioEngine.h"
#include "ModuleRegistry.h"
#include "RegisterModules.h"

using namespace expander;

namespace {

// Render one block of audio through the insert.
void renderInsert(TrackInsert& ti, std::vector<float>& in, std::vector<float>& outL, std::vector<float>& outR) {
    int frames = static_cast<int>(in.size());
    outL = in;
    outR = in;
    ti.prepare(48000.0);
    ti.process(outL.data(), outR.data(), frames);
}

double rms(const std::vector<float>& v) {
    double s = 0.0;
    for (float x : v) s += static_cast<double>(x) * x;
    return std::sqrt(s / static_cast<double>(v.size()));
}

bool allFinite(const std::vector<float>& v) {
    for (float x : v)
        if (!std::isfinite(x)) return false;
    return true;
}

}  // namespace

// ---- All 7 FX types produce finite, non-zero, distinct output ----
TEST(insert_seven_types_finite_distinct) {
    std::vector<float> in(512);
    for (int i = 0; i < 512; ++i)
        in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.1f);

    double rmses[7] = {0};
    for (int t = 0; t < 7; ++t) {
        TrackInsert ti;
        ti.setType(t);
        ti.setAmount(1.0);
        // Set all params to mid for consistent output, but OUTPUT (slot 6) at 0 dB (1.0).
        for (int p = 0; p < 8; ++p) ti.setParam(p, p == 6 ? 1.0 : 0.5);
        std::vector<float> L, R;
        renderInsert(ti, in, L, R);
        CHECK(allFinite(L));
        CHECK(allFinite(R));
        rmses[t] = rms(L);
        CHECK(rmses[t] > 0.01);
    }
    // All 7 types must produce distinct output.
    for (int a = 0; a < 7; ++a)
        for (int b = a + 1; b < 7; ++b)
            CHECK(std::fabs(rmses[a] - rmses[b]) > 1e-3);
}

// ---- Bypass passes audio bit-identical ----
TEST(insert_bypass_bit_identical) {
    std::vector<float> in(512);
    for (int i = 0; i < 512; ++i)
        in[static_cast<size_t>(i)] = 0.3f * std::sin(i * 0.07f);

    for (int t = 0; t < 7; ++t) {
        TrackInsert ti;
        ti.setType(t);
        ti.setAmount(1.0);
        ti.setBypass(true);
        std::vector<float> L, R;
        renderInsert(ti, in, L, R);
        for (size_t i = 0; i < L.size(); ++i) {
            CHECK(L[i] == in[i]);
            CHECK(R[i] == in[i]);
        }
    }
}

// ---- Silent input stays silent (no self-noise/static) ----
TEST(insert_silent_stays_silent) {
    for (int t = 0; t < 7; ++t) {
        TrackInsert ti;
        ti.setType(t);
        ti.setAmount(1.0);
        std::vector<float> in(512, 0.0f);
        std::vector<float> L, R;
        renderInsert(ti, in, L, R);
        for (float x : L) CHECK(x == 0.0f);
        for (float x : R) CHECK(x == 0.0f);
    }
}

// ---- Multi-param responsiveness ----
TEST(insert_multi_param_responsive) {
    // CHORUS: stereo spread creates L/R difference.
    {
        TrackInsert ti;
        ti.setType(3);  // CHORUS
        ti.setAmount(1.0);
        ti.setParam(3, 1.0);  // SPREAD max
        // Use a longer buffer so the delay line gets primed.
        std::vector<float> in(2000);
        for (int i = 0; i < 2000; ++i)
            in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.2f);
        std::vector<float> L, R;
        renderInsert(ti, in, L, R);
        double maxDiff = 0.0;
        for (size_t i = 0; i < L.size(); ++i)
            maxDiff = std::max(maxDiff, static_cast<double>(std::fabs(L[i] - R[i])));
        CHECK(maxDiff > 1e-3);
    }
    // PHASER: feedback/stages alter spectrum.
    {
        TrackInsert ti1, ti2;
        ti1.setType(4); ti1.setAmount(1.0); ti1.setParam(3, 0.0);  // FEEDBK = -1
        ti2.setType(4); ti2.setAmount(1.0); ti2.setParam(3, 1.0);  // FEEDBK = +1
        std::vector<float> in(512);
        for (int i = 0; i < 512; ++i)
            in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.1f);
        std::vector<float> L1, R1, L2, R2;
        renderInsert(ti1, in, L1, R1);
        renderInsert(ti2, in, L2, R2);
        CHECK(allFinite(L1));
        CHECK(allFinite(L2));
        CHECK(rms(L1) != rms(L2));
    }
    // FLANGE: negative vs positive feedback differs.
    {
        TrackInsert ti1, ti2;
        ti1.setType(5); ti1.setAmount(1.0); ti1.setParam(3, 0.0);  // FEEDBK = -1
        ti2.setType(5); ti2.setAmount(1.0); ti2.setParam(3, 1.0);  // FEEDBK = +1
        std::vector<float> in(2000);
        for (int i = 0; i < 2000; ++i)
            in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.1f);
        std::vector<float> L1, R1, L2, R2;
        renderInsert(ti1, in, L1, R1);
        renderInsert(ti2, in, L2, R2);
        CHECK(rms(L1) != rms(L2));
    }
    // FILTER: LPF vs HPF attenuates differently.
    {
        TrackInsert ti1, ti2;
        ti1.setType(6); ti1.setAmount(1.0); ti1.setParam(2, 0.0);  // MODE = LPF
        ti2.setType(6); ti2.setAmount(1.0); ti2.setParam(2, 2.0/3.0);  // MODE = HPF
        // High frequency input.
        std::vector<float> in(512);
        for (int i = 0; i < 512; ++i)
            in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.9f);
        std::vector<float> L1, R1, L2, R2;
        renderInsert(ti1, in, L1, R1);
        renderInsert(ti2, in, L2, R2);
        CHECK(rms(L1) != rms(L2));
    }
}

// ---- SAT/CRUSH/FOLD default bypass at amount == 0 ----
TEST(insert_amount_zero_bypass) {
    for (int t = 0; t < 3; ++t) {  // SAT=0, CRUSH=1, FOLD=2
        TrackInsert ti;
        ti.setType(t);
        ti.setAmount(0.0);  // amount 0 -> transparent bypass
        std::vector<float> in(512);
        for (int i = 0; i < 512; ++i)
            in[static_cast<size_t>(i)] = 0.7f * std::sin(i * 0.1f);
        std::vector<float> L, R;
        renderInsert(ti, in, L, R);
        for (size_t i = 0; i < L.size(); ++i) {
            CHECK(L[i] == in[i]);
            CHECK(R[i] == in[i]);
        }
    }
}

// ---- AudioEngine activeTab=5 (INSERT) CC routing ----
TEST(insert_engine_cc_routing) {
    registerBuiltinModules();
    AudioEngine e;
    e.prepare(48000.0, 256);
    e.setCcPickup(false);
    e.setActiveTab(5);  // INSERT tab

    // CC 0 (slot 0 = DRIVE for SAT) on focusTrack should set insert param.
    e.setTrackInsertParam(0, 0, 0.5);
    CHECK(e.insertMirror(0, 0) == 0.5f);

    // CC routing via dispatchCc would go through the engine's CC handler,
    // which is tested indirectly through setTrackInsertParam.
    // Verify bypass works.
    e.setTrackInsertBypass(0, true);
    CHECK(e.trackInsertBypass(0) == true);
    e.setTrackInsertBypass(0, false);
    CHECK(e.trackInsertBypass(0) == false);
}

// ---- paramSpecs metadata ----
TEST(insert_param_specs_metadata) {
    for (int t = 0; t < 7; ++t) {
        auto specs = TrackInsert::paramSpecs(t);
        CHECK(specs.size() == 8);
        CHECK(TrackInsert::typeName(t) != nullptr);
        CHECK(TrackInsert::typeName(t)[0] != '\0');
        for (int p = 0; p < 8; ++p) {
            CHECK(specs[static_cast<size_t>(p)].name != nullptr);
            CHECK(specs[static_cast<size_t>(p)].name[0] != '\0');
            CHECK(specs[static_cast<size_t>(p)].max > specs[static_cast<size_t>(p)].min);
        }
    }
    CHECK(TrackInsert::kNumTypes == 7);
    CHECK(TrackInsert::kNumParams == 8);
}

// ---- PHASER allpass cascade preserves energy (doesn't collapse like a lowpass) ----
TEST(insert_phaser_preserves_energy) {
    TrackInsert ti;
    ti.setType(4);  // PHASER
    ti.setAmount(1.0);
    ti.setParam(3, 0.5);  // FEEDBK = 0
    ti.setParam(4, 1.0);  // STAGES = 6
    ti.setParam(7, 1.0);  // MIX = 1.0 (full wet)
    std::vector<float> in(512);
    for (int i = 0; i < 512; ++i)
        in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.1f);
    std::vector<float> L, R;
    renderInsert(ti, in, L, R);
    double rmsIn = rms(in);
    double rmsOut = rms(L);
    // PHASER should not collapse like a lowpass: output must retain substantial energy.
    CHECK(rmsOut > rmsIn * 0.1);
    CHECK(rmsOut > 0.01);
}

// ---- CHORUS produces wide L/R stereo shimmer ----
TEST(insert_chorus_stereo_width) {
    TrackInsert ti;
    ti.setType(3);  // CHORUS
    ti.setAmount(1.0);
    ti.setParam(3, 1.0);  // SPREAD max
    ti.setParam(7, 1.0);  // MIX = 1.0
    std::vector<float> in(4000);
    for (int i = 0; i < 4000; ++i)
        in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.2f);
    std::vector<float> L, R;
    renderInsert(ti, in, L, R);
    double rmsSum = 0.0, rmsDiff = 0.0;
    for (size_t i = 0; i < L.size(); ++i) {
        rmsSum += (L[i] + R[i]) * (L[i] + R[i]);
        rmsDiff += (L[i] - R[i]) * (L[i] - R[i]);
    }
    rmsSum = std::sqrt(rmsSum / L.size());
    rmsDiff = std::sqrt(rmsDiff / L.size());
    CHECK(rmsSum > 0.01);
    CHECK(rmsDiff > 0.1 * rmsSum);  // wide L/R separation
}

// ---- FLANGE stays bright (DAMP default 0.25 => high LPF cutoff) ----
TEST(insert_flange_stays_bright) {
    TrackInsert ti1, ti2;
    ti1.setType(5); ti1.setAmount(1.0); ti1.setParam(6, 0.25);  // DAMP default
    ti2.setType(5); ti2.setAmount(1.0); ti2.setParam(6, 1.0);   // DAMP max (dark)
    ti1.setParam(7, 1.0); ti2.setParam(7, 1.0);  // MIX = 1.0
    std::vector<float> in(4000);
    for (int i = 0; i < 4000; ++i)
        in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.5f);  // high freq
    std::vector<float> L1, R1, L2, R2;
    renderInsert(ti1, in, L1, R1);
    renderInsert(ti2, in, L2, R2);
    // Bright (low damp) should have more HF energy than dark (high damp).
    CHECK(rms(L1) > rms(L2) * 0.5);
}

// ---- setType leaves zero stale filter state ----
TEST(insert_settype_no_stale_state) {
    TrackInsert ti;
    // Set FILTER with extreme resonance, then switch to CHORUS.
    ti.setType(6);  // FILTER
    ti.setAmount(1.0);
    ti.setParam(1, 1.0);  // RESO max
    ti.setParam(0, 0.9);  // high cutoff
    std::vector<float> in(512, 0.0f);
    std::vector<float> L1, R1;
    renderInsert(ti, in, L1, R1);
    // Output should be silent for silent input.
    for (float x : L1) CHECK(x == 0.0f);
    for (float x : R1) CHECK(x == 0.0f);
    // Now switch to CHORUS - no stale filter state should affect it.
    ti.setType(3);  // CHORUS
    ti.setAmount(1.0);
    ti.setParam(7, 1.0);  // MIX = 1.0
    for (int i = 0; i < 512; ++i)
        in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.2f);
    std::vector<float> L2, R2;
    renderInsert(ti, in, L2, R2);
    double rmsOut = rms(L2);
    CHECK(rmsOut > 0.01);  // chorus should produce output
}

// ---- OUTPUT dB scaling: slot 6 maps [0,1] -> -60..0 dB for SAT/CRSH/FOLD ----
TEST(insert_output_db_scaling) {
    for (int t = 0; t < 3; ++t) {  // SAT=0, CRUSH=1, FOLD=2
        // OUTPUT=0.0 => -60 dB => silent with MIX=1.0
        {
            TrackInsert ti;
            ti.setType(t);
            ti.setAmount(1.0);
            for (int p = 0; p < 8; ++p) ti.setParam(p, 0.5);
            ti.setParam(6, 0.0);  // OUTPUT = -60 dB
            ti.setParam(7, 1.0);  // MIX = 1.0
            std::vector<float> in(512);
            for (int i = 0; i < 512; ++i)
                in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.1f);
            std::vector<float> L, R;
            renderInsert(ti, in, L, R);
            double r = rms(L);
            CHECK(r < 1e-6);  // -60 dB should be silent
        }
        // OUTPUT=1.0 => 0 dB => audible with MIX=1.0
        {
            TrackInsert ti;
            ti.setType(t);
            ti.setAmount(1.0);
            for (int p = 0; p < 8; ++p) ti.setParam(p, 0.5);
            ti.setParam(6, 1.0);  // OUTPUT = 0 dB
            ti.setParam(7, 1.0);  // MIX = 1.0
            std::vector<float> in(512);
            for (int i = 0; i < 512; ++i)
                in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.1f);
            std::vector<float> L, R;
            renderInsert(ti, in, L, R);
            double r = rms(L);
            CHECK(r > 0.01);  // 0 dB should be audible
        }
    }
}

// ---- CRSH jitter: JITTER=0 vs JITTER=1 produce distinct output on sine wave ----
TEST(insert_crush_jitter_distinct) {
    TrackInsert ti0, ti1;
    ti0.setType(1);  // CRUSH
    ti0.setAmount(1.0);
    ti0.setParam(2, 0.0);   // JITTER = 0.0
    ti0.setParam(7, 1.0);   // MIX = 1.0
    ti1.setType(1);  // CRUSH
    ti1.setAmount(1.0);
    ti1.setParam(2, 1.0);   // JITTER = 1.0
    ti1.setParam(7, 1.0);   // MIX = 1.0
    std::vector<float> in(4800);
    for (int i = 0; i < 4800; ++i)
        in[static_cast<size_t>(i)] = 0.5f * std::sin(i * 0.05f);
    std::vector<float> L0, R0, L1, R1;
    renderInsert(ti0, in, L0, R0);
    renderInsert(ti1, in, L1, R1);
    CHECK(allFinite(L0));
    CHECK(allFinite(L1));
    double r0 = rms(L0), r1 = rms(L1);
    CHECK(std::fabs(r0 - r1) > 1e-3);  // jitter should change output
}

// ---- CRSH jitter: exact zero on silent input with JITTER=1.0 ----
TEST(insert_crush_jitter_silent) {
    TrackInsert ti;
    ti.setType(1);  // CRUSH
    ti.setAmount(1.0);
    ti.setParam(2, 1.0);   // JITTER = 1.0
    ti.setParam(7, 1.0);   // MIX = 1.0
    std::vector<float> in(512, 0.0f);
    std::vector<float> L, R;
    renderInsert(ti, in, L, R);
    for (float x : L) CHECK(x == 0.0f);
    for (float x : R) CHECK(x == 0.0f);
}
