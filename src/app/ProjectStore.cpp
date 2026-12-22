#include "ProjectStore.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include "SessionJson.h"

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
            ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            out.push_back('_');
            continue;
        }
        if (ch == '.' && i + 1 < end && raw[i + 1] == '.') {
            out.push_back('_');
            ++i;
            continue;
        }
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
    return juce::File(juce::String(ProjectStore::rootDir()));
}

struct GlobalPrefs {
    DeviceProfile profile;
    std::string audioDevice, midiDevice, paletteStr;
    int palette = 0;
    std::string customBg, customFg, recordingsDir, wavetablesDir, vizId;
    bool vizAutoQueue = false;
    int vizIntervalSec = 15;
    std::vector<std::string> vizQueue;
    int ccBank = 1;
    bool ccFocus = true;
    bool ccPickup = false;
    bool lfoCcLock = false;
    bool usbSend = true;
    int activeTab = 0;
    int selectedChannel = 0;
    int selectedTrack = 0;
    std::string activePerfSetName = "DEFAULT";
};

GlobalPrefs saveGlobals(const Session& s) {
    GlobalPrefs g;
    g.profile = s.profile;
    g.audioDevice = s.audioDevice;
    g.midiDevice = s.midiDevice;
    g.palette = s.palette;
    g.customBg = s.customBg;
    g.customFg = s.customFg;
    g.recordingsDir = s.recordingsDir;
    g.wavetablesDir = s.wavetablesDir;
    g.vizId = s.vizId;
    g.vizAutoQueue = s.vizAutoQueue;
    g.vizIntervalSec = s.vizIntervalSec;
    g.vizQueue = s.vizQueue;
    g.ccBank = s.ccBank;
    g.ccFocus = s.ccFocus;
    g.ccPickup = s.ccPickup;
    g.lfoCcLock = s.lfoCcLock;
    g.usbSend = s.usbSend;
    g.activeTab = s.activeTab;
    g.selectedChannel = s.selectedChannel;
    g.selectedTrack = s.selectedTrack;
    g.activePerfSetName = s.activePerfSetName;
    return g;
}

void restoreGlobals(Session& s, const GlobalPrefs& g) {
    s.profile = g.profile;
    s.audioDevice = g.audioDevice;
    s.midiDevice = g.midiDevice;
    s.palette = g.palette;
    s.customBg = g.customBg;
    s.customFg = g.customFg;
    s.recordingsDir = g.recordingsDir;
    s.wavetablesDir = g.wavetablesDir;
    s.vizId = g.vizId;
    s.vizAutoQueue = g.vizAutoQueue;
    s.vizIntervalSec = g.vizIntervalSec;
    s.vizQueue = g.vizQueue;
    s.ccBank = g.ccBank;
    s.ccFocus = g.ccFocus;
    s.ccPickup = g.ccPickup;
    s.lfoCcLock = g.lfoCcLock;
    s.usbSend = g.usbSend;
    s.activeTab = g.activeTab;
    s.selectedChannel = g.selectedChannel;
    s.selectedTrack = g.selectedTrack;
    s.activePerfSetName = g.activePerfSetName;
}

}  // namespace

std::string ProjectStore::rootDir() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("expander").getChildFile("projects").getFullPathName().toStdString();
}

std::vector<std::string> ProjectStore::list(const std::string& customDir) {
    std::vector<std::string> names;
    juce::File dir = dirFor(customDir);
    if (!dir.isDirectory()) return names;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.json")) {
        names.push_back(f.getFileNameWithoutExtension().toStdString());
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool ProjectStore::saveFromSession(const std::string& name, const Session& s, const std::string& customDir) {
    const std::string safe = sanitizeName(name);
    if (safe.empty()) return false;
    juce::File dir = dirFor(customDir);
    dir.createDirectory();
    juce::var v = SessionJson::toVar(s);
    auto* obj = v.getDynamicObject();
    if (obj) {
        const char* globals[] = {
            "audioDevice", "midiDevice", "palette", "customBg", "customFg",
            "recordingsDir", "wavetablesDir", "vizId", "vizAutoQueue", "vizIntervalSec",
            "vizQueue", "ccBank", "ccFocus", "ccPickup", "lfoCcLock", "usbSend",
            "activeTab", "selectedChannel", "selectedTrack", "deviceMode"
        };
        // profile not serialized as object; deviceMode stripped. Global prefs listed in task.
        for (const char* k : globals) obj->removeProperty(k);
        // activePerfSetName is global-ish? Task says preserve activePerfSetName, and strip global keys list includes activePerfSetName? Task list includes activePerfSetName in preserve list, so strip it from project file.
        obj->removeProperty("activePerfSetName");
        obj->setProperty("format", "digispander-project");
    }
    const juce::String json = juce::JSON::toString(v, true);
    return dir.getChildFile(juce::String(safe) + ".json").replaceWithText(json);
}

bool ProjectStore::loadIntoSession(const std::string& name, Session& s, const std::string& customDir) {
    const std::string safe = sanitizeName(name);
    if (safe.empty()) return false;
    juce::File dir = dirFor(customDir);
    juce::File f = dir.getChildFile(juce::String(safe) + ".json");
    if (!f.existsAsFile()) return false;
    GlobalPrefs g = saveGlobals(s);
    Session loaded = SessionJson::load(f);
    // If file has no currentProjectName, set it.
    if (loaded.currentProjectName.empty()) loaded.currentProjectName = safe;
    restoreGlobals(loaded, g);
    s = loaded;
    return true;
}

bool ProjectStore::remove(const std::string& name, const std::string& customDir) {
    const std::string safe = sanitizeName(name);
    if (safe.empty()) return false;
    juce::File dir = dirFor(customDir);
    juce::File f = dir.getChildFile(juce::String(safe) + ".json");
    if (!f.existsAsFile()) return false;
    return f.deleteFile();
}

void ProjectStore::resetProjectInSession(Session& s) {
    GlobalPrefs g = saveGlobals(s);
    s.reset();
    restoreGlobals(s, g);
    s.currentProjectName.clear();
}

bool ProjectStore::loadProjectSession(const std::string& name, const Session& rigTemplate, Session& outSession, const std::string& customDir) {
    outSession = rigTemplate;
    return loadIntoSession(name, outSession, customDir);
}

}  // namespace expander
