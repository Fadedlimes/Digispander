#include "PresetStore.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include "ModuleRegistry.h"
#include "ParameterMap.h"

namespace expander {

namespace {
std::string homeConfig() {
    const juce::File f = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                             .getChildFile("expander");
    return f.getFullPathName().toStdString();
}
juce::File dirFor(const std::string& moduleId) {
    return juce::File(juce::String(homeConfig()) + "/presets/" + juce::String(moduleId));
}
std::string sanitizeName(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    // trim leading whitespace
    size_t start = 0;
    while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) ++start;
    size_t end = raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end-1]))) --end;
    for (size_t i = start; i < end; ++i) {
        char ch = raw[i];
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            out.push_back('_');
            continue;
        }
        // strip ".."
        if (ch == '.' && i + 1 < end && raw[i+1] == '.') {
            out.push_back('_');
            ++i;
            continue;
        }
        out.push_back(ch);
    }
    // trim again
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
    size_t s2 = 0;
    while (s2 < out.size() && std::isspace(static_cast<unsigned char>(out[s2]))) ++s2;
    if (s2) out.erase(0, s2);
    return out;
}

}  // namespace

std::string PresetStore::rootDir() { return homeConfig() + "/presets"; }

std::string PresetStore::moduleDir(const std::string& moduleId) {
    return dirFor(moduleId).getFullPathName().toStdString();
}

std::vector<std::string> PresetStore::list(const std::string& moduleId) {
    std::vector<std::string> names;
    juce::File dir = dirFor(moduleId);
    if (!dir.isDirectory()) return names;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.json")) {
        names.push_back(f.getFileNameWithoutExtension().toStdString());
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool PresetStore::save(const PresetData& p) {
    const std::string safeName = sanitizeName(p.name);
    if (p.moduleId.empty() || safeName.empty()) return false;
    juce::File dir = dirFor(p.moduleId);
    dir.createDirectory();
    auto obj = juce::var(new juce::DynamicObject());
    obj.getDynamicObject()->setProperty("moduleId", juce::String(p.moduleId));
    obj.getDynamicObject()->setProperty("name", juce::String(safeName));
    juce::Array<juce::var> pa;
    for (double v : p.params) pa.add(v);
    obj.getDynamicObject()->setProperty("params", juce::var(pa));
    if (p.hasArp) {
        juce::Array<juce::var> aa;
        for (double v : p.arp) aa.add(v);
        obj.getDynamicObject()->setProperty("arp", juce::var(aa));
    }
    if (p.hasConfig) {
        juce::Array<juce::var> ca;
        for (double v : p.configParams) ca.add(v);
        obj.getDynamicObject()->setProperty("configParams", juce::var(ca));
    }
    const juce::String js = juce::JSON::toString(obj);
    return dir.getChildFile(juce::String(safeName) + ".json").replaceWithText(js);
}

bool PresetStore::load(const std::string& moduleId, const std::string& name, PresetData& out) {
    const std::string safeName = sanitizeName(name);
    if (safeName.empty()) return false;
    juce::File f = dirFor(moduleId).getChildFile(juce::String(safeName) + ".json");
    if (!f.existsAsFile()) return false;
    const juce::var v = juce::JSON::parse(f.loadFileAsString());
    if (!v.isObject()) return false;
    out = PresetData{};
    out.moduleId = v.getProperty("moduleId", juce::String(moduleId)).toString().toStdString();
    out.name = v.getProperty("name", juce::String(name)).toString().toStdString();
    const juce::var pv = v.getProperty("params", juce::var());
    const auto* pa = pv.getArray();
    if (pa) for (int i = 0; i < 16 && i < pa->size(); ++i) out.params[static_cast<size_t>(i)] = (*pa)[i];
    const juce::var av = v.getProperty("arp", juce::var());
    const auto* aa = av.getArray();
    if (aa) {
        out.hasArp = true;
        for (int i = 0; i < 8 && i < aa->size(); ++i) out.arp[static_cast<size_t>(i)] = (*aa)[i];
    }
    const juce::var cv = v.getProperty("configParams", juce::var());
    const auto* ca = cv.getArray();
    if (ca) {
        out.hasConfig = true;
        for (int i = 0; i < 8 && i < ca->size(); ++i) out.configParams[static_cast<size_t>(i)] = (*ca)[i];
    }
    return true;
}

bool PresetStore::remove(const std::string& moduleId, const std::string& name) {
    const std::string safeName = sanitizeName(name);
    if (safeName.empty()) return false;
    juce::File f = dirFor(moduleId).getChildFile(juce::String(safeName) + ".json");
    if (!f.existsAsFile()) return false;
    return f.deleteFile();
}

bool PresetStore::seedFactory(const std::string& moduleId) {
    if (!list(moduleId).empty()) return false;
    auto mod = createModule(moduleId);
    if (!mod) return false;
    PresetData base;
    base.moduleId = moduleId;
    base.hasArp = mod->supportsArp();
    base.hasConfig = mod->numConfigParams() > 0;
    for (int i = 0; i < 16; ++i) {
        const ParamSpec& ps = mod->params()[i];
        base.params[static_cast<size_t>(i)] = valueToNorm(ps, ps.def);
    }
    if (base.hasConfig) {
        for (int i = 0; i < 8; ++i) {
            if (i < mod->numConfigParams()) {
                const ParamSpec& ps = mod->configParams()[i];
                base.configParams[static_cast<size_t>(i)] = valueToNorm(ps, ps.def);
            } else {
                base.configParams[static_cast<size_t>(i)] = 0.5;
            }
        }
    }
    for (int i = 0; i < 8; ++i) base.arp[static_cast<size_t>(i)] = (i == 7) ? 0.4 : 0.0;
    base.name = "INIT";
    save(base);
    // WARM / BRIGHT: vary only continuous, non-VOL parameters.  Discrete
    // selectors (Choice / PdCurve / numChoices>0) and VOL (slot 15) stay at INIT
    // so a "gentle variation" never scrambles a mode or fades the level out.
    auto isDiscrete = [&](int i) {
        const ParamSpec& ps = mod->params()[i];
        return ps.numChoices > 0 || ps.hint == WidgetHint::Choice ||
               ps.hint == WidgetHint::PdCurve;
    };
    PresetData a = base;
    a.name = "WARM";
    for (int i = 0; i < 16; ++i)
        if (i != 15 && !isDiscrete(i))
            a.params[static_cast<size_t>(i)] = std::clamp(base.params[static_cast<size_t>(i)] * 0.8, 0.0, 1.0);
    save(a);
    PresetData b = base;
    b.name = "BRIGHT";
    for (int i = 0; i < 16; ++i)
        if (i != 15 && !isDiscrete(i))
            b.params[static_cast<size_t>(i)] =
                std::clamp(0.5 + (base.params[static_cast<size_t>(i)] - 0.5) * 0.6 + 0.15, 0.0, 1.0);
    save(b);
    return true;
}

}  // namespace expander