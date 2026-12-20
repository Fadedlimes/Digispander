#include "RegisterModules.h"

#include <memory>

#include "ModuleRegistry.h"
#include "complex/ComplexModule.h"
#include "tb303/Tb303Module.h"
#include "vapoly/VaPolyModule.h"
#include "fm/FmModule.h"
#include "pd/PdModule.h"
#include "granular/GranularModule.h"
#include "thump/ThumpModule.h"
#include "alloy/AlloyModule.h"
#include "monobox/MonoBoxModule.h"
#include "rings/RingsModule.h"
#include "plaits/PlaitsModule.h"
#include "strata/StrataModule.h"
#include "stratim/StratimModule.h"
#include "superwave/SuperWaveModule.h"
#include "flute/FluteModule.h"
#include "sublab/SublabModule.h"

namespace expander {

void registerBuiltinModules() {
    registerModule("tb303", [] { return std::unique_ptr<Module>(new Tb303Module()); });
    registerModule("vapoly", [] { return std::unique_ptr<Module>(new VaPolyModule()); });
    registerModule("fm", [] { return std::unique_ptr<Module>(new FmModule()); });
    registerModule("pd", [] { return std::unique_ptr<Module>(new PdModule()); });
    registerModule("granular", [] { return std::unique_ptr<Module>(new GranularModule()); });
    registerModule("thump", [] { return std::unique_ptr<Module>(new ThumpModule()); });
    registerModule("alloy", [] { return std::unique_ptr<Module>(new AlloyModule()); });
    registerModule("monobox", [] { return std::unique_ptr<Module>(new MonoBoxModule()); });
    registerModule("rings", [] { return std::unique_ptr<Module>(new RingsModule()); });
    registerModule("plaits", [] { return std::unique_ptr<Module>(new PlaitsModule()); });
    registerModule("strata", [] { return std::unique_ptr<Module>(new StrataModule()); });
    registerModule("stratim", [] { return std::unique_ptr<Module>(new StratimModule()); });
    registerModule("superwave", [] { return std::unique_ptr<Module>(new SuperWaveModule()); });
    registerModule("flute", [] { return std::unique_ptr<Module>(new FluteModule()); });
    registerModule("complex", [] { return std::unique_ptr<Module>(new ComplexModule()); });
    registerModule("sublab", [] { return std::unique_ptr<Module>(new SublabModule()); });
}

}  // namespace expander