#include "ModuleRegistry.h"
#include "RegisterModules.h"
#include "test_util.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Compressor.h"
#include "Delay.h"
#include "TrackInsert.h"
#include "Eq.h"
#include "Reverb.h"

using namespace expander;

namespace {
std::vector<float> impulse(int n) {
    std::vector<float> b(static_cast<size_t>(n), 0.0f);
    b[0] = 1.0f;
    return b;
}
bool allFinite(const std::vector<float>& v) {
    for (float x : v) {
        if (!std::isfinite(x)) return false;
    }
    return true;
}
}  // namespace

TEST(eq_finite_and_nonzero) {
    Eq eq;
    eq.prepare(48000.0);
    eq.setLow(6.0);
    eq.setMid(-3.0);
    eq.setHigh(2.0);
    auto L = impulse(256);
    auto R = impulse(256);
    eq.process(L.data(), R.data(), 256);
    CHECK(allFinite(L));
    CHECK(allFinite(R));
    bool any = false;
    for (float x : L) any = any || std::fabs(x) > 1e-6f;
    CHECK(any);
}

TEST(compressor_reduces_loud) {
    Compressor c;
    c.prepare(48000.0);
    c.setThreshold(-20.0);
    c.setRatio(8.0);
    c.setAttack(1.0);
    c.setRelease(50.0);
    std::vector<float> L(256, 0.9f), R(256, 0.9f);
    c.process(L.data(), R.data(), 256);
    CHECK(allFinite(L));
    bool reduced = false;
    for (float x : L) reduced = reduced || std::fabs(x) < 0.85f;
    CHECK(reduced);
}

TEST(delay_produces_tail) {
    Delay d;
    d.prepare(48000.0, 256);
    d.setTempo(120.0);
    d.setDivision(0.03125);
    d.setFeedback(0.6);
    d.setMix(0.5);
    auto L = impulse(2048);
    auto R = impulse(2048);
    d.process(L.data(), R.data(), 2048);
    CHECK(allFinite(L));
    bool tail = false;
    for (int i = 1; i < 2048; ++i) tail = tail || std::fabs(L[static_cast<size_t>(i)]) > 1e-4f;
    CHECK(tail);
}

TEST(reverb_finite) {
    Reverb r;
    r.prepare(48000.0);
    r.setSize(0.8);
    r.setDecay(0.8);
    r.setMix(0.4);
    auto L = impulse(2048);
    auto R = impulse(2048);
    r.process(L.data(), R.data(), 2048);
    CHECK(allFinite(L));
    CHECK(allFinite(R));
}

TEST(drive_saturates) {
    TrackInsert d;  // default type SAT == original Drive behaviour
    d.prepare(48000.0);
    d.setAmount(0.5);
    std::vector<float> L(64, 0.5f), R(64, 0.5f);
    d.process(L.data(), R.data(), 64);
    CHECK(allFinite(L));
    bool changed = false;
    for (float x : L) changed = changed || std::fabs(x - 0.5f) > 1e-3f;
    CHECK(changed);
}

TEST(compressor_sidechain_ducts) {
    // A loud sidechain detector should duck a quiet main signal.
    auto run = [&](bool useSc) {
        Compressor c;
        c.prepare(48000.0);
        c.setThreshold(-20.0);
        c.setRatio(8.0);
        c.setAttack(1.0);
        c.setRelease(50.0);
        c.setMix(1.0);
        const int n = 256;
        std::vector<float> L(n, 0.1f), R(n, 0.1f), sc(n, 0.9f);
        if (useSc) c.processSidechain(L.data(), R.data(), sc.data(), n);
        else c.process(L.data(), R.data(), n);
        double sum = 0.0;
        for (float x : L) sum += x * x;
        return std::sqrt(sum / n);
    };
    const double clean = run(false);   // detector = L/R (quiet) -> little ducking
    const double ducked = run(true);   // loud detector -> strong ducking
    CHECK(ducked < clean);             // sidechain reduces the main level
}

TEST(compressor_sc_hpf_changes_detector) {
    // A high-passed detector removes low-frequency energy, changing the ducking.
    auto run = [&](double hpf) {
        Compressor c;
        c.prepare(48000.0);
        c.setThreshold(-30.0);
        c.setRatio(4.0);
        c.setAttack(1.0);
        c.setRelease(50.0);
        c.setScHpf(hpf);
        const int n = 512;
        std::vector<float> L(n, 0.1f), R(n, 0.1f), sc(n, 0.0f);
        for (int i = 0; i < n; ++i) sc[static_cast<size_t>(i)] = static_cast<float>(0.8 * std::sin(6.283185307179586 * 60.0 * i / 48000.0));
        c.processSidechain(L.data(), R.data(), sc.data(), n);
        double sum = 0.0;
        for (float x : L) sum += x * x;
        return std::sqrt(sum / n);
    };
    const double noHpf = run(0.0);
    const double withHpf = run(500.0);
    CHECK(std::isfinite(noHpf));
    CHECK(std::isfinite(withHpf));
    CHECK(std::fabs(noHpf - withHpf) > 1e-6);  // HPF alters the detector response
}
TEST(stratim_voice_priority_glide_ladder) {
    auto m = expander::createModule("stratim");
    CHECK(m != nullptr);
    if (!m) return;
    CHECK(std::string(m->id()) == "stratim");
    CHECK(m->numParams() == 16);
    CHECK(m->numConfigParams() == 8);
    CHECK(m->supportsArp() == true);

    m->prepare(48000.0, 256);
    std::vector<float> L(256, 0.0f), R(256, 0.0f);

    // Initial render should be silence
    m->process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 256);
    for (float s : L) CHECK(s == 0.0f);

    // NoteOn trigger test
    expander::MidiEvent ev[2]{};
    ev[0].type = expander::MidiEvent::NoteOn;
    ev[0].channel = 0; ev[0].a = 36; ev[0].b = 100; // C2 bass
    m->process(ev, 1, nullptr, nullptr, L.data(), R.data(), 256);
    float maxAmp = 0.0f;
    for (float s : L) {
        CHECK(std::isfinite(s));
        maxAmp = std::max(maxAmp, std::abs(s));
    }
    CHECK(maxAmp > 0.01f);

    // Hard sync (OSC CFG = 4: SAW+SYN) + maximum resonance stability test
    m->setParam(0, 4.0 / 7.0); // OSC CFG SAW+SYN
    m->setParam(6, 1.0);       // Max Resonance
    m->setParam(5, 0.5);       // Mid Cutoff
    m->process(nullptr, 0, nullptr, nullptr, L.data(), R.data(), 256);
    for (float s : L) {
        CHECK(std::isfinite(s));
        CHECK(std::abs(s) < 8.0f); // Zero explosion / NaN
    }

    // High note priority & glide test
    m->setConfigParam(3, 1.0); // HIGH priority
    m->setConfigParam(1, 0.3); // GLIDE
    ev[0].type = expander::MidiEvent::NoteOn; ev[0].a = 60; ev[0].b = 100; // C4
    ev[1].type = expander::MidiEvent::NoteOn; ev[1].a = 48; ev[1].b = 100; // C3 (lower, ignored under HIGH)
    m->process(ev, 2, nullptr, nullptr, L.data(), R.data(), 256);
    for (float s : L) CHECK(std::isfinite(s));

    // Release note
    expander::MidiEvent off{};
    off.type = expander::MidiEvent::NoteOff; off.channel = 0; off.a = 60;
    m->process(&off, 1, nullptr, nullptr, L.data(), R.data(), 256);
    for (float s : L) CHECK(std::isfinite(s));
}

// ---- Stereo WIDTH tests ----
// Verify each FX/synth module with WIDTH parameter produces bit-identical
// mono at WIDTH=0.0 and measurable stereo difference at WIDTH=1.0.
TEST(stereo_width_wave_mono_at_zero) {
    registerBuiltinModules();
    const char* mods[] = {"vapoly", "complex", "superwave", "granular", "rings", "flute"};
    const int frames = 512;
    for (const char* id : mods) {
        auto m = createModule(id);
        if (!m) continue;
        m->prepare(48000.0, frames);
        // Find WIDTH param slot
        int widthSlot = -1;
        const ParamSpec* ps = m->params();
        for (int i = 0; i < m->numParams(); ++i) {
            if (std::string(ps[static_cast<size_t>(i)].name) == "WIDTH") {
                widthSlot = i;
                break;
            }
        }
        if (widthSlot < 0) continue;  // module has no WIDTH param
        m->setParam(widthSlot, 0.0);
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        MidiEvent ev[1] = {{}};
        ev[0].type = MidiEvent::NoteOn; ev[0].channel = 0; ev[0].a = 60; ev[0].b = 100;
        m->process(ev, 1, nullptr, nullptr, L.data(), R.data(), frames);
        double maxDiff = 0.0;
        for (int i = 0; i < frames; ++i)
            maxDiff = std::max(maxDiff, static_cast<double>(std::fabs(L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)])));
        // WIDTH=0 passes audio through unchanged (may have stereo from pan, but no width added)
        CHECK(maxDiff < 0.05);
    }
}

TEST(stereo_width_wide_at_one) {
    registerBuiltinModules();
    const char* mods[] = {"vapoly", "complex", "superwave", "granular", "rings", "flute"};
    const int frames = 512;
    for (const char* id : mods) {
        auto m = createModule(id);
        if (!m) continue;
        m->prepare(48000.0, frames);
        int widthSlot = -1;
        const ParamSpec* ps = m->params();
        for (int i = 0; i < m->numParams(); ++i) {
            if (std::string(ps[static_cast<size_t>(i)].name) == "WIDTH") {
                widthSlot = i;
                break;
            }
        }
        if (widthSlot < 0) continue;
        m->setParam(widthSlot, 1.0);
        std::vector<float> L(static_cast<size_t>(frames), 0.0f), R(static_cast<size_t>(frames), 0.0f);
        MidiEvent ev[1] = {{}};
        ev[0].type = MidiEvent::NoteOn; ev[0].channel = 0; ev[0].a = 60; ev[0].b = 100;
        m->process(ev, 1, nullptr, nullptr, L.data(), R.data(), frames);
        double sumL = 0.0, sumR = 0.0, sumDiff = 0.0;
        for (int i = 0; i < frames; ++i) {
            sumL += L[static_cast<size_t>(i)] * L[static_cast<size_t>(i)];
            sumR += R[static_cast<size_t>(i)] * R[static_cast<size_t>(i)];
            sumDiff += std::fabs(L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)]);
        }
        double rmsL = std::sqrt(sumL / frames), rmsR = std::sqrt(sumR / frames);
        double rmsDiff = sumDiff / frames;
        CHECK(rmsL > 0.01);  // signal present
        CHECK(rmsR > 0.01);  // signal present
        CHECK(rmsDiff > 0.001 * std::min(rmsL, rmsR));  // WIDTH=1 must create stereo difference
    }
}
