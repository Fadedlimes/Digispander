#include "test_util.h"

#include <vector>

#include "Compressor.h"
#include "Delay.h"
#include "Drive.h"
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
    Drive d;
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