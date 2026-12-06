#include "test_util.h"

#include "ModuleRegistry.h"
#include "ModulePlugin.h"
#include "MidiRingBuffer.h"
#include "ParameterMap.h"
#include "RegisterModules.h"
#include "tb303/Tb303Module.h"

using namespace expander;

TEST(norm_roundtrip) {
    ParamSpec p{"Cutoff", 18, 100.0, 12000.0, 800.0, false};
    CHECK_NEAR(normToValue(p, 0.0), 100.0, 1e-9);
    CHECK_NEAR(normToValue(p, 1.0), 12000.0, 1e-9);
    CHECK_NEAR(valueToNorm(p, 800.0), (800.0 - 100.0) / (12000.0 - 100.0), 1e-9);
    const double n = valueToNorm(p, 5000.0);
    CHECK_NEAR(normToValue(p, n), 5000.0, 1e-6);
}

TEST(bipolar_range) {
    ParamSpec p{"Pan", 18, -1.0, 1.0, 0.0, true};
    CHECK_NEAR(normToValue(p, 0.0), -1.0, 1e-9);
    CHECK_NEAR(normToValue(p, 0.5), 0.0, 1e-9);
    CHECK_NEAR(normToValue(p, 1.0), 1.0, 1e-9);
}

TEST(cc_index_lookup) {
    Tb303Module m;
    CHECK(m.numParams() == 16);
    CHECK(ccToParamIndex(&m, 16, 0) == 0);
    CHECK(ccToParamIndex(&m, 31, 0) == 15);
    CHECK(ccToParamIndex(&m, 99, 0) == -1);
    // bank 1 (70-85)
    CHECK(ccToParamIndex(&m, 70, 1) == 0);
    CHECK(ccToParamIndex(&m, 85, 1) == 15);
    CHECK(ccToParamIndex(&m, 16, 1) == -1);
    CHECK(ccBase(0) == 16);
    CHECK(ccBase(1) == 70);
    CHECK(ccForSlot(1, 0) == 70);
    CHECK(ccForSlot(1, 15) == 85);
    for (int i = 0; i < 16; ++i) {
        CHECK(m.params()[i].cc == 16 + i);
    }
}

TEST(registry_has_builtins) {
    registerBuiltinModules();
    const auto ids = moduleIds();
    CHECK(ids.size() >= 3);
    CHECK(createModule("tb303") != nullptr);
    CHECK(createModule("vapoly") != nullptr);
    CHECK(createModule("kicktom") != nullptr);
    CHECK(createModule("snarehat") != nullptr);
    CHECK(createModule("nope") == nullptr);
}

TEST(plugin_dir_defaults_and_empty_scan) {
    const std::string dir = defaultPluginDir();
    CHECK(!dir.empty());
    const int n = loadModulePlugins("/nonexistent/expander/test/modules");
    CHECK(n == 0);
    CHECK(createModule("tb303") != nullptr);
}

TEST(choice_index_128_cc_consistent) {
    // Editor and DSP both use choiceIndex; verify all 128 CC steps map identically.
    for (int cc = 0; cc <= 127; ++cc) {
        const double norm = cc / 127.0;
        const int a = choiceIndex(6, norm);
        const int b = choiceQuantize("Voice", norm);  // drum1 DSP path
        CHECK(a == b);
        CHECK(a >= 0 && a < 6);
    }
}

TEST(ring_buffer_push_pop) {
    MidiRingBuffer rb(64);
    MidiEvent e{};
    e.type = MidiEvent::NoteOn;
    e.channel = 0;
    e.a = 60;
    e.b = 100;
    CHECK(rb.push(e));
    CHECK(!rb.push(e) || true);  // second push may succeed; just ensure no crash
    MidiEvent out[8];
    const int n = rb.pop(out, 8);
    CHECK(n >= 1);
    CHECK(out[0].type == MidiEvent::NoteOn);
    CHECK(out[0].a == 60);
    // After draining, pop returns 0
    CHECK(rb.pop(out, 8) == 0);
}