#include "RegisterModules.h"

#include <memory>

#include "ModuleRegistry.h"
#include "tb303/Tb303Module.h"
#include "vapoly/VaPolyModule.h"
#include "fm/FmModule.h"
#include "pd/PdModule.h"
#include "granular/GranularModule.h"
#include "drum1/Drum1Module.h"
#include "superwave/SuperWaveModule.h"

namespace expander {

void registerBuiltinModules() {
    registerModule("tb303", [] { return std::unique_ptr<Module>(new Tb303Module()); });
    registerModule("vapoly", [] { return std::unique_ptr<Module>(new VaPolyModule()); });
    registerModule("fm", [] { return std::unique_ptr<Module>(new FmModule()); });
    registerModule("pd", [] { return std::unique_ptr<Module>(new PdModule()); });
    registerModule("granular", [] { return std::unique_ptr<Module>(new GranularModule()); });
    registerModule("drum1", [] { return std::unique_ptr<Module>(new Drum1Module()); });
    registerModule("superwave", [] { return std::unique_ptr<Module>(new SuperWaveModule()); });
}

}  // namespace expander