#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "VizModule.h"

namespace expander {

using VizFactory = std::function<std::unique_ptr<VizModule>()>;

struct VizEntry {
    std::string id;
    std::string name;
    std::string description;
    bool autoDefault = true;
    VizFactory factory;
};

class VizRegistry {
public:
    static VizRegistry& instance();

    void registerViz(const std::string& id, const std::string& name,
                     const std::string& description, bool autoDefault, VizFactory factory);
    int count() const;
    const VizEntry& entry(int index) const;
    int indexOfId(const std::string& id) const;
    std::unique_ptr<VizModule> create(const std::string& id) const;

private:
    std::vector<VizEntry> entries_;
};

}  // namespace expander