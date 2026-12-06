#include "test_util.h"

#include <cmath>

#include "AudioEngine.h"
#include "ModuleRegistry.h"
#include "ParameterMap.h"
#include "RegisterModules.h"
#include "Session.h"

using namespace expander;

TEST(session_reset_seeds_module_defaults) {
    registerBuiltinModules();

    Session s;
    s.reset();  // default channelModule = tb303

    auto tb = createModule("tb303");
    const ParamSpec& cut = tb->params()[2];
    const ParamSpec& res = tb->params()[3];
    const ParamSpec& vol = tb->params()[15];

    CHECK_NEAR(s.channelParam[0][2], valueToNorm(cut, cut.def), 1e-6);
    CHECK_NEAR(s.channelParam[0][3], valueToNorm(res, res.def), 1e-6);
    CHECK_NEAR(s.channelParam[0][15], valueToNorm(vol, vol.def), 1e-6);
    CHECK(s.channelParam[0][15] > 0.9);  // tb303 VOL def 0 dB -> ~1.0
    CHECK(std::fabs(s.channelParam[0][15] - 0.5) > 0.1);  // not the old 0.5

    Session v;
    v.channelModule[0] = "vapoly";
    v.reset();
    auto vp = createModule("vapoly");
    CHECK_NEAR(v.channelParam[0][15], valueToNorm(vp->params()[15], vp->params()[15].def), 1e-6);
    CHECK(v.channelParam[0][15] > 0.9);  // vapoly VOL def 0 dB -> ~1.0
}

TEST(audioengine_setmodule_and_setparam_sync_mirror) {
    registerBuiltinModules();

    AudioEngine e;
    e.prepare(48000.0, 256);
    e.setModule(0, createModule("tb303"));

    auto tb = createModule("tb303");
    for (int i = 0; i < 16; ++i)
        CHECK_NEAR(e.paramMirror(0, i), valueToNorm(tb->params()[i], tb->params()[i].def), 1e-6);

    e.setChannelParam(0, 15, 0.3);
    CHECK_NEAR(e.paramMirror(0, 15), 0.3, 1e-6);
    e.setChannelParam(0, 2, 0.75);
    CHECK_NEAR(e.paramMirror(0, 2), 0.75, 1e-6);

    // Switching modules re-seeds the mirror to the new module's defaults.
    e.setModule(0, createModule("superwave"));
    auto sw = createModule("superwave");
    for (int i = 0; i < 16; ++i)
        CHECK_NEAR(e.paramMirror(0, i), valueToNorm(sw->params()[i], sw->params()[i].def), 1e-6);
}