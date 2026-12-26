#include "SessionJson.h"
#include <juce_graphics/juce_graphics.h>

#include "ModuleRegistry.h"
#include "ParameterMap.h"
#include "TrackInsert.h"

namespace expander {

namespace {
juce::var arrayToVar(const std::array<double, 16>& a) {
    juce::Array<juce::var> arr;
    for (double v : a) arr.add(v);
    return juce::var(arr);
}
void varToArray(const juce::var& v, std::array<double, 16>& a) {
    if (v.isArray()) {
        const auto* arr = v.getArray();
        for (int i = 0; i < 16 && i < arr->size(); ++i) {
            a[static_cast<size_t>(i)] = (*arr)[i];
        }
    }
}
juce::var arrayToVar24(const std::array<double, 24>& a) {
    juce::Array<juce::var> arr;
    for (double v : a) arr.add(v);
    return juce::var(arr);
}
void varToArray24(const juce::var& v, std::array<double, 24>& a) {
    if (v.isArray()) {
        const auto* arr = v.getArray();
        for (int i = 0; i < 24 && i < arr->size(); ++i) {
            a[static_cast<size_t>(i)] = (*arr)[i];
        }
    }
}
juce::var arrayToVar8(const std::array<double, 8>& a) {
    juce::Array<juce::var> arr;
    for (double v : a) arr.add(v);
    return juce::var(arr);
}
void varToArray8(const juce::var& v, std::array<double, 8>& a) {
    if (v.isArray()) {
        const auto* arr = v.getArray();
        for (int i = 0; i < 8 && i < arr->size(); ++i) {
            a[static_cast<size_t>(i)] = (*arr)[i];
        }
    }
}
}  // namespace

juce::var SessionJson::toVar(const Session& s) {
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    juce::Array<juce::var> mods;
    for (const auto& m : s.channelModule) mods.add(juce::var(m));
    obj->setProperty("channelModule", juce::var(mods));

    juce::Array<juce::var> cparams;
    for (const auto& p : s.channelParam) cparams.add(arrayToVar(p));
    obj->setProperty("channelParam", juce::var(cparams));

    juce::Array<juce::var> carps;
    for (const auto& a : s.channelArp) carps.add(arrayToVar8(a));
    obj->setProperty("channelArp", juce::var(carps));
    juce::Array<juce::var> clfos;
    for (const auto& l : s.channelLfo) clfos.add(arrayToVar24(l));
    obj->setProperty("channelLfo", juce::var(clfos));
    juce::Array<juce::var> ccfgs;
    for (const auto& c : s.channelConfigParam) ccfgs.add(arrayToVar8(c));
    obj->setProperty("channelConfigParam", juce::var(ccfgs));
    obj->setProperty("lfoCcLock", s.lfoCcLock);

    juce::Array<juce::var> ccMaps;
    for (const auto& c : s.customCcMap) {
        juce::Array<juce::var> row;
        for (int v : c) row.add(v);
        ccMaps.add(juce::var(row));
    }
    obj->setProperty("customCcMap", juce::var(ccMaps));

    auto setArr = [&](const char* key, const std::array<double, 16>& a) {
        obj->setProperty(key, arrayToVar(a));
    };
    setArr("channelGain", s.channelGain);
    setArr("channelPan", s.channelPan);
    setArr("channelSendDelay", s.channelSendDelay);
    setArr("channelSendReverb", s.channelSendReverb);
    setArr("trackGain", s.trackGain);
    setArr("trackPan", s.trackPan);
    setArr("trackLow", s.trackLow);
    setArr("trackMid", s.trackMid);
    setArr("trackHigh", s.trackHigh);
    setArr("trackDrive", s.trackDrive);
    setArr("trackSendDelay", s.trackSendDelay);
    setArr("trackSendReverb", s.trackSendReverb);
    {
        juce::Array<juce::var> tf;
        for (int v : s.trackFxType) tf.add(v);
        obj->setProperty("trackFxType", juce::var(tf));
    }
    {
        juce::Array<juce::var> tit;
        for (int t = 0; t < kNumTracks; ++t)
            tit.add(s.trackInsertType[static_cast<size_t>(t)]);
        obj->setProperty("trackInsertType", juce::var(tit));
    }
    {
        juce::Array<juce::var> tipp;
        for (int t = 0; t < kNumTracks; ++t) {
            juce::Array<juce::var> tp;
            for (int ss = 0; ss < 8; ++ss)
                tp.add(s.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(ss)]);
            tipp.add(juce::var(tp));
        }
        obj->setProperty("trackInsertParam", juce::var(tipp));
    }
    {
        juce::Array<juce::var> tib;
        for (int t = 0; t < kNumTracks; ++t)
            tib.add(s.trackInsertBypass[static_cast<size_t>(t)]);
        obj->setProperty("trackInsertBypass", juce::var(tib));
    }

    obj->setProperty("delayBpm", s.delayBpm);
    obj->setProperty("delayDivision", s.delayDivision);
    obj->setProperty("delayPingPong", s.delayPingPong);
    obj->setProperty("delayFeedback", s.delayFeedback);
    obj->setProperty("delayDamping", s.delayDamping);
    obj->setProperty("delayMix", s.delayMix);
    obj->setProperty("delayType", s.delayType);
    obj->setProperty("reverbSize", s.reverbSize);
    obj->setProperty("reverbDecay", s.reverbDecay);
    obj->setProperty("reverbDamping", s.reverbDamping);
    obj->setProperty("reverbMix", s.reverbMix);
    obj->setProperty("reverbType", s.reverbType);
    obj->setProperty("masterThreshold", s.masterThreshold);
    obj->setProperty("masterRatio", s.masterRatio);
    obj->setProperty("masterAttack", s.masterAttack);
    obj->setProperty("masterRelease", s.masterRelease);
    obj->setProperty("masterMakeup", s.masterMakeup);
    obj->setProperty("masterGain", s.masterGain);
    obj->setProperty("masterScSource", s.masterScSource);
    obj->setProperty("masterScHpf", s.masterScHpf);
    obj->setProperty("masterCompMix", s.masterCompMix);
    obj->setProperty("usbSend", s.usbSend);
    obj->setProperty("ccFocus", s.ccFocus);
    obj->setProperty("ccPickup", s.ccPickup);
    obj->setProperty("activeTab", s.activeTab);
    obj->setProperty("selectedChannel", s.selectedChannel);
    obj->setProperty("selectedTrack", s.selectedTrack);
    obj->setProperty("vizId", juce::String(s.vizId));
    obj->setProperty("vizAutoQueue", s.vizAutoQueue);
    obj->setProperty("vizIntervalSec", s.vizIntervalSec);
    {
        juce::Array<juce::var> vq;
        for (const auto& id : s.vizQueue) vq.add(juce::String(id));
        obj->setProperty("vizQueue", juce::var(vq));
    }
    obj->setProperty("audioDevice", juce::String(s.audioDevice));
    obj->setProperty("midiDevice", juce::String(s.midiDevice));
    obj->setProperty("palette", s.palette);
    obj->setProperty("customBg", juce::String(s.customBg));
    obj->setProperty("customFg", juce::String(s.customFg));
    obj->setProperty("recordingsDir", juce::String(s.recordingsDir));
    obj->setProperty("wavetablesDir", juce::String(s.wavetablesDir));
    obj->setProperty("strataUserWav", juce::String(s.strataUserWav));
    obj->setProperty("ccBank", s.ccBank);
    obj->setProperty("deviceMode", static_cast<int>(s.profile.mode));
    obj->setProperty("currentProjectName", juce::String(s.currentProjectName));
    obj->setProperty("activePerfSetName", juce::String(s.activePerfSetName));
    {
        juce::Array<juce::var> mutes, solos;
        for (int t = 0; t < kNumChannels; ++t) {
            mutes.add(s.trackUserMute[static_cast<size_t>(t)]);
            solos.add(s.trackUserSolo[static_cast<size_t>(t)]);
        }
        obj->setProperty("trackUserMute", juce::var(mutes));
        obj->setProperty("trackUserSolo", juce::var(solos));
    }
    {
        juce::Array<juce::var> cps;
        for (int t = 0; t < kNumChannels; ++t) {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            o->setProperty("numSteps", s.channelPatterns[static_cast<size_t>(t)].numSteps);
            juce::Array<juce::var> notes;
            for (int i = 0; i < kMaxSeqNotes; ++i) {
                const auto& sn = s.channelPatterns[static_cast<size_t>(t)].notes[static_cast<size_t>(i)];
                if (!sn.active) continue;
                juce::DynamicObject::Ptr n = new juce::DynamicObject();
                n->setProperty("step", (int)sn.step);
                n->setProperty("note", (int)sn.note);
                n->setProperty("len", (int)sn.length);
                n->setProperty("vel", (int)sn.velocity);
                n->setProperty("acc", sn.accent);
                n->setProperty("sld", sn.slide);
                notes.add(juce::var(n.get()));
            }
            o->setProperty("notes", juce::var(notes));
            cps.add(juce::var(o.get()));
        }
        obj->setProperty("channelPatterns", juce::var(cps));
    }
    return juce::var(obj.get());
}

Session SessionJson::fromVar(const juce::var& v) {
    Session s;
    s.reset();
    if (!v.isObject()) return s;
    auto* obj = v.getDynamicObject();
    if (obj == nullptr) return s;

    if (obj->hasProperty("channelModule")) {
        const auto* arr = obj->getProperty("channelModule").getArray();
        if (arr != nullptr) {
            for (int i = 0; i < 16 && i < arr->size(); ++i) {
                s.channelModule[static_cast<size_t>(i)] = (*arr)[i].toString().toStdString();
            }
        }
    }
    if (obj->hasProperty("channelParam")) {
        const auto* arr = obj->getProperty("channelParam").getArray();
        if (arr != nullptr) {
            for (int i = 0; i < 16 && i < arr->size(); ++i) {
                varToArray((*arr)[i], s.channelParam[static_cast<size_t>(i)]);
            }
        }
    }
    if (obj->hasProperty("channelArp")) {
        const auto* arr = obj->getProperty("channelArp").getArray();
        if (arr != nullptr) {
            for (int i = 0; i < 16 && i < arr->size(); ++i) {
                varToArray8((*arr)[i], s.channelArp[static_cast<size_t>(i)]);
            }
        }
    }
    if (obj->hasProperty("channelLfo")) {
        const auto* arr = obj->getProperty("channelLfo").getArray();
        if (arr != nullptr) {
            for (int i = 0; i < 16 && i < arr->size(); ++i) {
                varToArray24((*arr)[i], s.channelLfo[static_cast<size_t>(i)]);
            }
        }
        // Legacy 16-entry channelLfo: slots 16..23 keep their LFO defaults (set by reset()).
    }
    if (obj->hasProperty("channelConfigParam")) {
        const auto* arr = obj->getProperty("channelConfigParam").getArray();
        if (arr != nullptr) {
            for (int i = 0; i < 16 && i < arr->size(); ++i) {
                varToArray8((*arr)[i], s.channelConfigParam[static_cast<size_t>(i)]);
            }
        }
    } else {
        for (int c = 0; c < 16; ++c) {
            auto mod = createModule(s.channelModule[static_cast<size_t>(c)]);
            for (int i = 0; i < 8; ++i) {
                if (mod && i < mod->numConfigParams()) {
                    s.channelConfigParam[static_cast<size_t>(c)][static_cast<size_t>(i)] =
                        valueToNorm(mod->configParams()[i], mod->configParams()[i].def);
                } else {
                    s.channelConfigParam[static_cast<size_t>(c)][static_cast<size_t>(i)] = 0.5;
                }
            }
        }
    }
    if (obj->hasProperty("lfoCcLock")) s.lfoCcLock = obj->getProperty("lfoCcLock");
    if (obj->hasProperty("customCcMap")) {
        const auto* arr = obj->getProperty("customCcMap").getArray();
        if (arr != nullptr) {
            for (int i = 0; i < 16 && i < arr->size(); ++i) {
                const auto* row = (*arr)[i].getArray();
                if (row) for (int j = 0; j < 16 && j < row->size(); ++j)
                    s.customCcMap[static_cast<size_t>(i)][static_cast<size_t>(j)] = (*row)[j];
            }
        }
    }
    // Never default to 40 BPM: a missing/zero BPM slot falls back to 120 (norm 0.40).
    for (auto& a : s.channelArp)
        if (a[static_cast<size_t>(7)] <= 0.0) a[static_cast<size_t>(7)] = 0.4;
    auto getArr = [&](const char* key, std::array<double, 16>& a) {
        if (obj->hasProperty(key)) varToArray(obj->getProperty(key), a);
    };
    getArr("channelGain", s.channelGain);
    getArr("channelPan", s.channelPan);
    getArr("channelSendDelay", s.channelSendDelay);
    getArr("channelSendReverb", s.channelSendReverb);
    getArr("trackGain", s.trackGain);
    getArr("trackPan", s.trackPan);
    getArr("trackLow", s.trackLow);
    getArr("trackMid", s.trackMid);
    getArr("trackHigh", s.trackHigh);
    getArr("trackDrive", s.trackDrive);
    getArr("trackSendDelay", s.trackSendDelay);
    getArr("trackSendReverb", s.trackSendReverb);
    if (obj->hasProperty("trackFxType")) {
        const auto* arr = obj->getProperty("trackFxType").getArray();
        if (arr != nullptr) {
            for (int i = 0; i < kNumTracks && i < arr->size(); ++i) {
                int v = (*arr)[i];
                s.trackFxType[static_cast<size_t>(i)] = std::clamp(v, 0, 2);
            }
        }
    }
    if (obj->hasProperty("trackInsertType")) {
        const auto* arr = obj->getProperty("trackInsertType").getArray();
        if (arr != nullptr) {
            for (int i = 0; i < kNumTracks && i < arr->size(); ++i) {
                int v = (*arr)[i];
                s.trackInsertType[static_cast<size_t>(i)] = std::clamp(v, 0, 6);
            }
        }
    }
    if (obj->hasProperty("trackInsertParam")) {
        const auto* arr = obj->getProperty("trackInsertParam").getArray();
        if (arr != nullptr) {
            for (int t = 0; t < kNumTracks && t < arr->size(); ++t) {
                const auto* tp = (*arr)[t].getArray();
                if (tp != nullptr) {
                    for (int ss = 0; ss < 8 && ss < tp->size(); ++ss) {
                        s.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(ss)] = (*tp)[ss];
                    }
                }
            }
        }
    }
    // If a track's insert-param row is all zeros (legacy/corrupted save where
    // OUTPUT was -60 dB and MIX was 0.0), replace with the musical defaults for
    // that track's insert type so it sounds immediately.
    for (int t = 0; t < kNumTracks; ++t) {
        bool allZero = true;
        for (int ss = 0; ss < 8; ++ss) {
            if (s.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(ss)] != 0.0) {
                allZero = false;
                break;
            }
        }
        if (allZero) {
            auto specs = TrackInsert::paramSpecs(s.trackInsertType[static_cast<size_t>(t)]);
            for (int ss = 0; ss < 8; ++ss)
                s.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(ss)] =
                    valueToNorm(specs[static_cast<size_t>(ss)], specs[static_cast<size_t>(ss)].def);
        }
    }
    if (obj->hasProperty("trackInsertBypass")) {
        const auto* arr = obj->getProperty("trackInsertBypass").getArray();
        if (arr != nullptr) {
            for (int t = 0; t < kNumTracks && t < arr->size(); ++t) {
                s.trackInsertBypass[static_cast<size_t>(t)] = (bool)(*arr)[t];
            }
        }
    }

    auto getD = [&](const char* key, double& d) {
        if (obj->hasProperty(key)) d = obj->getProperty(key);
    };
    getD("delayBpm", s.delayBpm);
    getD("delayDivision", s.delayDivision);
    if (obj->hasProperty("delayPingPong")) s.delayPingPong = (bool)obj->getProperty("delayPingPong");
    getD("delayFeedback", s.delayFeedback);
    getD("delayDamping", s.delayDamping);
    getD("delayMix", s.delayMix);
    if (obj->hasProperty("delayType")) { int v = obj->getProperty("delayType"); s.delayType = std::clamp(v, 0, 2); }
    getD("reverbSize", s.reverbSize);
    getD("reverbDecay", s.reverbDecay);
    getD("reverbDamping", s.reverbDamping);
    getD("reverbMix", s.reverbMix);
    if (obj->hasProperty("reverbType")) { int v = obj->getProperty("reverbType"); s.reverbType = std::clamp(v, 0, 2); }
    getD("masterThreshold", s.masterThreshold);
    getD("masterRatio", s.masterRatio);
    getD("masterAttack", s.masterAttack);
    getD("masterRelease", s.masterRelease);
    getD("masterMakeup", s.masterMakeup);
    getD("masterGain", s.masterGain);
    if (obj->hasProperty("masterScSource")) {
        int v = obj->getProperty("masterScSource");
        if (v >= 33 && v <= 64) v -= 32;
        s.masterScSource = std::clamp(v, 0, 32);
    }
    getD("masterScHpf", s.masterScHpf);
    getD("masterCompMix", s.masterCompMix);
    if (obj->hasProperty("usbSend")) s.usbSend = obj->getProperty("usbSend");
    if (obj->hasProperty("ccFocus")) s.ccFocus = obj->getProperty("ccFocus");
    if (obj->hasProperty("ccPickup")) s.ccPickup = obj->getProperty("ccPickup");
    if (obj->hasProperty("activeTab")) s.activeTab = obj->getProperty("activeTab");
    if (obj->hasProperty("selectedChannel")) s.selectedChannel = obj->getProperty("selectedChannel");
    if (obj->hasProperty("selectedTrack")) s.selectedTrack = obj->getProperty("selectedTrack");
    if (obj->hasProperty("vizId")) s.vizId = obj->getProperty("vizId").toString().toStdString();
    if (obj->hasProperty("vizAutoQueue")) s.vizAutoQueue = obj->getProperty("vizAutoQueue");
    if (obj->hasProperty("vizIntervalSec")) s.vizIntervalSec = obj->getProperty("vizIntervalSec");
    if (obj->hasProperty("vizQueue")) {
        const auto* qa = obj->getProperty("vizQueue").getArray();
        if (qa) {
            s.vizQueue.clear();
            for (int i = 0; i < qa->size(); ++i)
                s.vizQueue.push_back((*qa)[i].toString().toStdString());
        }
    }
    if (obj->hasProperty("audioDevice")) s.audioDevice = obj->getProperty("audioDevice").toString().toStdString();
    if (obj->hasProperty("midiDevice")) s.midiDevice = obj->getProperty("midiDevice").toString().toStdString();
    if (obj->hasProperty("palette")) s.palette = obj->getProperty("palette");
    if (obj->hasProperty("customBg")) s.customBg = obj->getProperty("customBg").toString().toStdString();
    if (obj->hasProperty("customFg")) s.customFg = obj->getProperty("customFg").toString().toStdString();
    // Anti-brick guard
    if (s.palette == 16) {
        auto luma=[&](const std::string& hex){ juce::Colour c=juce::Colour::fromString(juce::String(hex)); return 0.299f*c.getRed()+0.587f*c.getGreen()+0.114f*c.getBlue(); };
        juce::Colour cb=juce::Colour::fromString(juce::String(s.customBg)), cf=juce::Colour::fromString(juce::String(s.customFg));
        if (cb==cf || std::fabs(luma(s.customBg)-luma(s.customFg)) < 24.0f) {
            s.palette = 0; s.customBg = "#0A0E14"; s.customFg = "#73D0FF";
        }
    }
    if (obj->hasProperty("recordingsDir")) s.recordingsDir = obj->getProperty("recordingsDir").toString().toStdString();
    if (obj->hasProperty("wavetablesDir")) s.wavetablesDir = obj->getProperty("wavetablesDir").toString().toStdString();
    if (obj->hasProperty("strataUserWav")) s.strataUserWav = obj->getProperty("strataUserWav").toString().toStdString();
    if (obj->hasProperty("currentProjectName")) s.currentProjectName = obj->getProperty("currentProjectName").toString().toStdString();
    if (obj->hasProperty("activePerfSetName")) s.activePerfSetName = obj->getProperty("activePerfSetName").toString().toStdString();
    if (obj->hasProperty("ccBank")) s.ccBank = obj->getProperty("ccBank");
    if (obj->hasProperty("deviceMode")) {
        const int m = obj->getProperty("deviceMode");
        const DeviceMode dm = (m == 1) ? DeviceMode::ST : (m == 2) ? DeviceMode::DT1
                              : (m == 3) ? DeviceMode::DN1 : (m == 4) ? DeviceMode::GEN : DeviceMode::DT2;
        s.profile = DeviceProfile::forMode(dm);
    }
    // Migrate legacy drum engines -> thump/alloy (preserve VOL slot 15).
    // drum1: voice 0/4 (KICK) -> thump, else alloy. kicktom -> thump, snarehat -> alloy.
    for (int c = 0; c < 16; ++c) {
        const std::string id = s.channelModule[static_cast<size_t>(c)];
        if (id != "drum1" && id != "kicktom" && id != "snarehat") continue;
        const int voice = choiceIndex(6, s.channelParam[static_cast<size_t>(c)][1]);
        const bool toThump = (id == "kicktom") || (id == "drum1" && (voice == 0 || voice == 4));
        const std::string nid = toThump ? "thump" : "alloy";
        auto mod = createModule(nid);
        s.channelModule[static_cast<size_t>(c)] = nid;
        if (mod) {
            const double keepVol = s.channelParam[static_cast<size_t>(c)][15];
            for (int i = 0; i < 16; ++i)
                s.channelParam[static_cast<size_t>(c)][static_cast<size_t>(i)] =
                    valueToNorm(mod->params()[i], mod->params()[i].def);
            s.channelParam[static_cast<size_t>(c)][7] = keepVol;  // legacy VOL (slot 15) -> new VOL (slot 7)
        }
    }
    if (obj->hasProperty("trackUserMute")) {
        const auto* arr = obj->getProperty("trackUserMute").getArray();
        if (arr) for (int t = 0; t < kNumChannels && t < arr->size(); ++t) s.trackUserMute[static_cast<size_t>(t)] = (bool)(*arr)[static_cast<size_t>(t)];
    }
    if (obj->hasProperty("trackUserSolo")) {
        const auto* arr = obj->getProperty("trackUserSolo").getArray();
        if (arr) for (int t = 0; t < kNumChannels && t < arr->size(); ++t) s.trackUserSolo[static_cast<size_t>(t)] = (bool)(*arr)[static_cast<size_t>(t)];
    }
    if (obj->hasProperty("channelPatterns")) {
        const auto* arr = obj->getProperty("channelPatterns").getArray();
        if (arr != nullptr) {
            for (int t = 0; t < kNumChannels && t < arr->size(); ++t) {
                s.channelPatterns[static_cast<size_t>(t)].clear();
                auto* o = (*arr)[static_cast<size_t>(t)].getDynamicObject();
                if (o == nullptr) continue;
                int ns = 16;
                if (o->hasProperty("numSteps")) ns = (int)o->getProperty("numSteps");
                if (ns < 1 || ns > kMaxPatternSteps) ns = kDefaultPatternSteps;
                s.channelPatterns[static_cast<size_t>(t)].numSteps = ns;
                const juce::Array<juce::var>* nArr = nullptr;
                if (o->hasProperty("notes")) nArr = o->getProperty("notes").getArray();
                if (nArr != nullptr) {
                    for (int i = 0; i < nArr->size(); ++i) {
                        auto* no = (*nArr)[static_cast<size_t>(i)].getDynamicObject();
                        if (no == nullptr) continue;
                        int step = 0, note = 60, len = 1, vel = 100;
                        if (no->hasProperty("step")) step = (int)no->getProperty("step");
                        if (no->hasProperty("note")) note = (int)no->getProperty("note");
                        if (no->hasProperty("len")) len = (int)no->getProperty("len");
                        if (no->hasProperty("vel")) vel = (int)no->getProperty("vel");
                        if (step < 0 || step >= kMaxPatternSteps) continue;
                        if (note < 0 || note > 127) continue;
                        if (len < 1) continue;
                        if (vel < 1) vel = 1;
                        if (vel > 127) vel = 127;
                        bool acc = false, sld = false;
                        if (no->hasProperty("acc")) acc = (bool)no->getProperty("acc");
                        if (no->hasProperty("sld")) sld = (bool)no->getProperty("sld");
                        s.channelPatterns[static_cast<size_t>(t)].addNote(
                            static_cast<uint8_t>(step), static_cast<uint8_t>(note),
                            static_cast<uint8_t>(len), static_cast<uint8_t>(vel), acc, sld);
                    }
                }
            }
        }
    }
    return s;
}

bool SessionJson::save(const Session& s, const juce::File& file) {
    const juce::var v = toVar(s);
    const juce::String json = juce::JSON::toString(v, true);
    file.getParentDirectory().createDirectory();  // fresh installs: never fail silently
    return file.replaceWithText(json);
}

Session SessionJson::load(const juce::File& file) {
    if (!file.existsAsFile()) {
        Session s;
        s.reset();
        return s;
    }
    const auto parsed = juce::JSON::parse(file);
    return fromVar(parsed);
}

}  // namespace expander