#include "PerformanceSet.h"

#include <algorithm>
#include <cctype>

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

namespace expander {

namespace {
std::string sanitizeName(const std::string& raw) {
    std::string out;
    size_t start = 0;
    while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) ++start;
    size_t end = raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1]))) --end;
    for (size_t i = start; i < end; ++i) {
        char ch = raw[i];
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|') { out.push_back('_'); continue; }
        if (ch == '.' && i + 1 < end && raw[i + 1] == '.') { out.push_back('_'); ++i; continue; }
        out.push_back(ch);
    }
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
    size_t s2 = 0;
    while (s2 < out.size() && std::isspace(static_cast<unsigned char>(out[s2]))) ++s2;
    if (s2) out.erase(0, s2);
    return out;
}
juce::File dirFor(const std::string& customDir) {
    if (!customDir.empty()) return juce::File(juce::String(customDir));
    return juce::File(juce::String(PerformanceSetStore::rootDir()));
}
}  // namespace

std::string PerformanceSetStore::rootDir() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("expander").getChildFile("sets").getFullPathName().toStdString();
}

std::vector<std::string> PerformanceSetStore::list(const std::string& customDir) {
    std::vector<std::string> names;
    juce::File dir = dirFor(customDir);
    if (!dir.isDirectory()) return names;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.json")) {
        names.push_back(f.getFileNameWithoutExtension().toStdString());
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool PerformanceSetStore::save(const PerformanceSet& set, const std::string& customDir) {
    std::string safe = sanitizeName(set.name);
    if (safe.empty()) safe = "DEFAULT";
    juce::File dir = dirFor(customDir);
    dir.createDirectory();
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty("name", juce::String(safe));
    obj->setProperty("quantize", static_cast<int>(set.quantize));
    obj->setProperty("midiProgramChange", set.midiProgramChange);
    juce::Array<juce::var> slots;
    for (const auto& sl : set.slots) {
        juce::DynamicObject::Ptr so = new juce::DynamicObject();
        so->setProperty("projectName", juce::String(sl.projectName));
        so->setProperty("follow", static_cast<int>(sl.follow));
        so->setProperty("lengthBars", sl.lengthBars);
        slots.add(juce::var(so.get()));
    }
    obj->setProperty("slots", juce::var(slots));
    const juce::String json = juce::JSON::toString(juce::var(obj.get()), true);
    return dir.getChildFile(juce::String(safe) + ".json").replaceWithText(json);
}

bool PerformanceSetStore::load(const std::string& name, PerformanceSet& out, const std::string& customDir) {
    const std::string safe = sanitizeName(name);
    if (safe.empty()) return false;
    juce::File dir = dirFor(customDir);
    juce::File f = dir.getChildFile(juce::String(safe) + ".json");
    if (!f.existsAsFile()) return false;
    const juce::var v = juce::JSON::parse(f.loadFileAsString());
    if (!v.isObject()) return false;
    auto* obj = v.getDynamicObject();
    if (!obj) return false;
    PerformanceSet ps;
    ps.name = safe;
    if (obj->hasProperty("name")) ps.name = obj->getProperty("name").toString().toStdString();
    if (ps.name.empty()) ps.name = safe;
    int q = obj->hasProperty("quantize") ? (int)obj->getProperty("quantize") : 2;
    q = std::clamp(q, 0, 4);
    ps.quantize = static_cast<PerfQuantize>(q);
    if (obj->hasProperty("midiProgramChange")) ps.midiProgramChange = (bool)obj->getProperty("midiProgramChange");
    if (obj->hasProperty("slots")) {
        const auto* arr = obj->getProperty("slots").getArray();
        if (arr) {
            for (int i = 0; i < 16 && i < arr->size(); ++i) {
                const auto* so = (*arr)[i].getDynamicObject();
                if (!so) continue;
                PerfSlot sl;
                if (so->hasProperty("projectName")) sl.projectName = so->getProperty("projectName").toString().toStdString();
                int fl = so->hasProperty("follow") ? (int)so->getProperty("follow") : 0;
                fl = std::clamp(fl, 0, 2);
                sl.follow = static_cast<PerfFollowAction>(fl);
                int lb = so->hasProperty("lengthBars") ? (int)so->getProperty("lengthBars") : 4;
                lb = std::clamp(lb, 1, 32);
                sl.lengthBars = lb;
                ps.slots[static_cast<size_t>(i)] = sl;
            }
        }
    }
    out = ps;
    return true;
}

bool PerformanceSetStore::remove(const std::string& name, const std::string& customDir) {
    const std::string safe = sanitizeName(name);
    if (safe.empty()) return false;
    juce::File dir = dirFor(customDir);
    juce::File f = dir.getChildFile(juce::String(safe) + ".json");
    if (!f.existsAsFile()) return false;
    return f.deleteFile();
}

}  // namespace expander
