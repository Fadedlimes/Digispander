#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Module.h"

namespace expander {

using ModuleFactory = std::function<std::unique_ptr<Module>()>;

void registerModule(const std::string& id, ModuleFactory factory);
std::unique_ptr<Module> createModule(const std::string& id);
std::vector<std::string> moduleIds();

}  // namespace expander