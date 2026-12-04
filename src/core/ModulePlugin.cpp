#include "ModulePlugin.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>

#include "ModuleRegistry.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

namespace expander {

namespace {

using CreateFn = Module* (*)();
using IdFn = const char* (*)();

struct LoadedPlugin {
    void* handle = nullptr;
    CreateFn create = nullptr;
    IdFn id = nullptr;
};

std::vector<LoadedPlugin>& loadedPlugins() {
    static std::vector<LoadedPlugin> v;
    return v;
}

bool isLibrary(const fs::path& p) {
#if defined(_WIN32)
    return p.extension() == ".dll";
#else
    const std::string name = p.filename().string();
    return name.rfind("lib", 0) == 0 || p.extension() == ".so" || p.extension() == ".dylib";
#endif
}

}  // namespace

std::string defaultPluginDir() {
    const char* home = std::getenv("HOME");
    const std::string base = (home != nullptr) ? std::string(home) : std::string(".");
    return (fs::path(base) / ".config" / "expander" / "modules").string();
}

int loadModulePlugins(const std::string& dir) {
    int loaded = 0;
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        return 0;
    }
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file() || !isLibrary(entry.path())) {
            continue;
        }
        const std::string path = entry.path().string();
#if defined(_WIN32)
        void* h = LoadLibraryA(path.c_str());
        if (h == nullptr) continue;
        const HMODULE mod = static_cast<HMODULE>(h);
        auto create = reinterpret_cast<CreateFn>(GetProcAddress(mod, "createExpanderModule"));
        auto id = reinterpret_cast<IdFn>(GetProcAddress(mod, "expanderModuleId"));
#else
        void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (h == nullptr) {
            std::fprintf(stderr, "[expander] plugin %s: %s\n", path.c_str(), dlerror());
            continue;
        }
        auto create = reinterpret_cast<CreateFn>(dlsym(h, "createExpanderModule"));
        auto id = reinterpret_cast<IdFn>(dlsym(h, "expanderModuleId"));
#endif
        if (create == nullptr) {
            std::fprintf(stderr, "[expander] plugin %s missing createExpanderModule\n", path.c_str());
#if !defined(_WIN32)
            dlclose(h);
#else
            FreeLibrary(static_cast<HMODULE>(h));
#endif
            continue;
        }
        const std::string modId = (id != nullptr) ? std::string(id()) : entry.path().stem().string();
        registerModule(modId, [create] { return std::unique_ptr<Module>(create()); });
        loadedPlugins().push_back({h, create, id});
        ++loaded;
    }
    return loaded;
}

}  // namespace expander