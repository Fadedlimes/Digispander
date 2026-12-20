#include "test_util.h"

#include <cmath>
#include <vector>

#include "ParameterMap.h"
#include "vapoly/VaPolyModule.h"
#include "superwave/SuperWaveModule.h"
#include "complex/ComplexModule.h"
#include "fm/FmModule.h"
#include "pd/PdModule.h"
#include "granular/GranularModule.h"

using namespace expander;

TEST(log_param_roundtrip) {
    ParamSpec f{"CUTOFF", 16, 20.0, 18000.0, 8000.0, false, WidgetHint::Filter};
    ParamSpec e{"ATK", 16, 1.0, 500.0, 5.0, false, WidgetHint::Envelope};
    ParamSpec d{"DECAY", 16, 0.0, 1.0, 0.5, false, WidgetHint::Envelope};
    CHECK(isLogParam(f));
    CHECK(isLogParam(e));
    CHECK(!isLogParam(d));  // 0..1 normalized stays linear
    const double ns[5] = {0.0, 0.25, 0.5, 0.75, 1.0};
    for (double n : ns) {
        CHECK_NEAR(valueToNorm(f, normToValue(f, n)), n, 1e-6);
        CHECK_NEAR(valueToNorm(e, normToValue(e, n)), n, 1e-6);
    }
}

TEST(superwave_width_stereo) {
    auto run = [&](float width) -> double {
        SuperWaveModule m;
        m.prepare(48000.0, 512);
        m.setParam(13, width);
        MidiEvent on{};
        on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
        std::vector<float> in(512, 0.0f), L(512), R(512);
        m.process(&on, 1, in.data(), in.data(), L.data(), R.data(), 512);
        double d = 0.0;
        for (int i = 0; i < 512; ++i) d += std::fabs(L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)]);
        return d;
    };
    const double w0 = run(0.0);
    const double w1 = run(1.0);
    CHECK(w1 > w0 + 1e-4);  // WIDTH widens stereo difference
}

TEST(biquad_reso_bounded) {
    const int frames = 512;
    std::vector<float> in(static_cast<size_t>(frames), 0.0f);
    MidiEvent on{};
    on.type = MidiEvent::NoteOn; on.a = 60; on.b = 100; on.sampleOffset = 0;
    auto peak = [&](Module& m, int resoSlot) -> double {
        m.prepare(48000.0, frames);
        m.setParam(resoSlot, 1.0);  // Q = 8.5
        std::vector<float> L(static_cast<size_t>(frames)), R(static_cast<size_t>(frames));
        m.process(&on, 1, in.data(), in.data(), L.data(), R.data(), frames);
        double p = 0.0;
        for (int i = 0; i < frames; ++i) {
            CHECK(std::isfinite(L[static_cast<size_t>(i)]));
            p = std::max(p, static_cast<double>(std::fabs(L[static_cast<size_t>(i)])));
        }
        return p;
    };
    VaPolyModule v; CHECK(peak(v, 4) < 2.0);
    SuperWaveModule s; CHECK(peak(s, 5) < 2.0);
    FmModule f; CHECK(peak(f, 13) < 2.0);
    PdModule p; CHECK(peak(p, 5) < 2.0);
    GranularModule g; CHECK(peak(g, 7) < 2.0);
    ComplexModule cx; CHECK(peak(cx, 13) < 2.0);
}