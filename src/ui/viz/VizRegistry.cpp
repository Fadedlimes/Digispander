#include "VizRegistry.h"

namespace expander {

VizRegistry& VizRegistry::instance() {
    static VizRegistry r;
    return r;
}

void VizRegistry::registerViz(const std::string& id, const std::string& name,
                              const std::string& description, bool autoDefault,
                              VizFactory factory) {
    for (auto& e : entries_)
        if (e.id == id) {
            e.name = name;
            e.description = description;
            e.autoDefault = autoDefault;
            e.factory = std::move(factory);
            return;
        }
    entries_.push_back(VizEntry{id, name, description, autoDefault, std::move(factory)});
}

int VizRegistry::count() const { return static_cast<int>(entries_.size()); }

const VizEntry& VizRegistry::entry(int index) const { return entries_[static_cast<size_t>(index)]; }

int VizRegistry::indexOfId(const std::string& id) const {
    for (int i = 0; i < count(); ++i)
        if (entries_[static_cast<size_t>(i)].id == id) return i;
    return -1;
}

std::unique_ptr<VizModule> VizRegistry::create(const std::string& id) const {
    for (const auto& e : entries_)
        if (e.id == id && e.factory) return e.factory();
    return nullptr;
}

}  // namespace expander