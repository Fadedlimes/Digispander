#pragma once

#include <array>
#include <string>
#include <vector>

namespace expander {

// Per-module JSON preset patches stored in
// ~/.config/expander/presets/<module_id>/<name>.json
struct PresetData {
    std::string moduleId;
    std::string name;
    std::array<double, 16> params{};
    std::array<double, 8> arp{};
    std::array<double, 8> configParams{};
    bool hasArp = false;
    bool hasConfig = false;
};

class PresetStore {
public:
    static std::string rootDir();                 // ~/.config/expander/presets
    static std::string moduleDir(const std::string& moduleId);
    static std::vector<std::string> list(const std::string& moduleId);   // sorted names
    static bool save(const PresetData& p);
    static bool load(const std::string& moduleId, const std::string& name, PresetData& out);
    static bool remove(const std::string& moduleId, const std::string& name);
    // Write 3 starter presets if the module dir is empty. Returns true if seeded.
    static bool seedFactory(const std::string& moduleId);
};

}  // namespace expander