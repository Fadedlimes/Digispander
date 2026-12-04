#pragma once

#include <string>
#include <vector>

namespace expander {

// Scans `dir` for shared libraries (lib*.so / *.dll / *.dylib) and loads each
// as a module plugin. A plugin must export:
//   extern "C" expander::Module* createExpanderModule();
// and may export:
//   extern "C" const char* expanderModuleId();
// Returns the number of plugins successfully loaded.
int loadModulePlugins(const std::string& dir);

// Default user plugin directory: ~/.config/expander/modules
std::string defaultPluginDir();

}  // namespace expander