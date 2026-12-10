#include "test_util.h"

#include <cmath>
#include <vector>

#include "ModLfo.h"
#include "../src/modules/tb303/Tb303Module.h"
#include "../src/modules/vapoly/VaPolyModule.h"

using namespace expander;

namespace {

MidiEvent noteOnEv(int note, int vel) {
    MidiEvent e{};
    e.type = MidiEvent::NoteOn; e.channel = 0; e.a = note; e.b = vel;
    return e;
}

float blockRms(const std::vector<float>& L) {
    double acc = 0.0;
    for (float v : L) acc += static_cast<double>(v) * v;
    return static_cast<float>(std::sqrt(acc / static_cast<double>(L.size())));
}

}  // namespace

TEST(lfo_subblock_phase_invariance) {
    // (a) Total phase after N x 512-sample advances must match 8N x 64-sample
    // advances at 0.5x sync, SPD norm 0.0 ("0.00"), 120 BPM (and FREE SPD 0).
    for (int cfg = 0; cfg < 2; ++cfg) {
        auto make = [&](ModLfo& l) {
            l.prepare(48000.0);
            l.setParam(0, 1.0 / 24.0);  // DEST = SYNTH slot 0
            l.setParam(1, 1.0 / 6.0);   // WAVE = SIN
            l.setParam(2, 0.0);         // SPD = 0.00
            l.setParam(3, (cfg == 0) ? (2.0 / 7.0) : 0.0);  // MULT x0.5 / FREE
            l.setParam(4, 0.5);         // FADE center (no fade)
            l.setParam(6, 0.0);         // MODE = FREE
            l.setParam(7, 1.0);         // DEPTH = +1
        };
        ModLfo whole, sub;
        make(whole);
        make(sub);
        float w = 0.0f, s = 0.0f;
        for (int i = 0; i < 500; ++i) {
            w = whole.advance(512, 120.0);
            for (int k = 0; k < 8; ++k) s = sub.advance(64, 120.0);
            CHECK_NEAR(w, s, 1e-5);
        }
        CHECK(std::fabs(w) > 0.1f);  // actually travelled (not stuck at 0)
    }
}

TEST(vapoly_envmod0_monotonic_sweep) {
    // (b) Square wave, ENVMOD=0: sweeping CUTOFF up on a held note must raise
    // RMS monotonically (no filter-env bump at note-on, no sustain squaring).
    VaPolyModule m;
    m.prepare(48000.0, 512);
    m.setParam(0, 1.0);   // WAVE = square
    m.setParam(1, 0.0);   // DETUNE mix 0 (single osc)
    m.setParam(4, 0.0);   // RESO = 0.5 (no resonant peak skewing the sweep)
    m.setParam(5, 0.0);   // ENVMOD = 0
    m.setParam(10, 0.8);  // SUS
    m.setParam(15, 1.0);  // VOL 0 dB
    m.setParam(3, 0.30);  // CUTOFF norm (20*900^0.3 ~= 154 Hz)
    std::vector<float> L(512, 0.0f), R(512, 0.0f);
    MidiEvent on = noteOnEv(60, 100);
    m.process(&on, 1, nullptr, nullptr, L.data(), R.data(), 512);

    // Settle at fixed cutoff: RMS must not bump up then fall back (env = 0).
    float settleMax = 0.0f, settleLast = 0.0f;
    for (int b = 0; b < 8; ++b) {
        m.process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 512);
        const float r = blockRms(L);
        settleMax = std::max(settleMax, r);
        settleLast = r;
    }
    CHECK(settleLast >= settleMax * 0.95f);

    // Sweep cutoff up: RMS monotonic non-decreasing (5% ripple allowance).
    float prev = settleLast;
    float last = settleLast;
    for (int i = 1; i <= 20; ++i) {
        m.setParam(3, 0.30 + 0.55 * static_cast<double>(i) / 20.0);
        m.process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 512);
        last = blockRms(L);
        CHECK(last >= prev * 0.95f);
        prev = last;
    }
    CHECK(last > settleLast * 1.5f);
}

TEST(tb303_low_cutoff_sweep_energy) {
    // (c) Resonance 0, ENVMOD 0: sweeping Cutoff norm 0.0 -> 0.34 must open
    // the filter from 20 Hz to ~200 Hz, strongly raising LF output energy.
    // (With the old 200 Hz TeeBeeFilter floor both ends clamped to 200 Hz and
    // the RMS would be unchanged.)
    Tb303Module m;
    m.prepare(48000.0, 512);
    m.setParam(3, 0.0);   // Resonance = 0
    m.setParam(4, 0.0);   // EnvMod = 0 (no env sweep masking the floor)
    m.setParam(10, 1.0);  // AmpSustain = 0 dB (held note stays alive)
    std::vector<float> L(512, 0.0f), R(512, 0.0f);
    MidiEvent on = noteOnEv(48, 100);  // 130.8 Hz fundamental
    m.setParam(2, 0.0);                // Cutoff = 20 Hz
    m.process(&on, 1, nullptr, nullptr, L.data(), R.data(), 512);
    float lowAvg = 0.0f;
    for (int b = 0; b < 4; ++b) {
        m.process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 512);
        lowAvg += blockRms(L);
    }
    lowAvg /= 4.0f;

    float highAvg = 0.0f;
    for (int i = 1; i <= 34; ++i) {  // norm 0.01..0.34 (~20 -> ~202 Hz)
        m.setParam(2, static_cast<double>(i) / 100.0);
        m.process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 512);
        if (i > 30) highAvg += blockRms(L);
    }
    highAvg /= 4.0f;
    CHECK(highAvg > lowAvg * 3.0f);
}
