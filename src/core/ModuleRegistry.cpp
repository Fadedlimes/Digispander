#include "ModuleRegistry.h"

#include <map>

namespace expander {

namespace {
std::map<std::string, ModuleFactory>& registry() {
    static std::map<std::string, ModuleFactory> r;
    return r;
}
}  // namespace

void registerModule(const std::string& id, ModuleFactory factory) {
    registry()[id] = std::move(factory);
}

std::unique_ptr<Module> createModule(const std::string& id) {
    auto it = registry().find(id);
    if (it == registry().end()) {
        // Backwards-compat alias: "swarm" sessions now load "complex".
        if (id == "swarm") {
            auto cit = registry().find("complex");
            if (cit != registry().end()) return cit->second();
        }
        return nullptr;
    }
    return it->second();
}

std::vector<std::string> moduleIds() {
    std::vector<std::string> ids;
    for (const auto& kv : registry()) {
        ids.push_back(kv.first);
    }
    return ids;
}

}  // namespace expander