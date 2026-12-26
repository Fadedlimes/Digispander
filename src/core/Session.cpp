#include "Session.h"

#include "ModuleRegistry.h"
#include "ParameterMap.h"
#include "TrackInsert.h"

namespace expander {

DeviceProfile DeviceProfile::forMode(DeviceMode m) {
    DeviceProfile p;
    p.mode = m;
    switch (m) {
        case DeviceMode::ST:  p.trackInputs = 12; p.activeChannels = 12; p.stereoTracks = true;  break;
        case DeviceMode::DT1: p.trackInputs = 8;  p.activeChannels = 8;  p.stereoTracks = false; break;
        case DeviceMode::DN1: p.trackInputs = 4;  p.activeChannels = 4;  p.stereoTracks = true;  break;
        case DeviceMode::GEN: p.trackInputs = 16; p.activeChannels = 16; p.stereoTracks = true;  break;
        default:              p.trackInputs = 16; p.activeChannels = 16; p.stereoTracks = true;  break;  // DT2
    }
    return p;
}

const char* DeviceProfile::label() const {
    switch (mode) {
        case DeviceMode::ST:  return "ST [12]";
        case DeviceMode::DT1: return "DT1 [8]";
        case DeviceMode::DN1: return "DN1 [4]";
        case DeviceMode::GEN: return "GEN [16]";
        default:              return "DT2 [16]";
    }
}

void Session::reset() {
    profile = DeviceProfile::forMode(DeviceMode::DT2);
    channelModule.fill("tb303");
    // Seed each channel's parameters from its module's ParamSpec defaults
    // (normalized).  Falls back to 0.5 only if the module is unavailable or the
    // index is out of range.
    for (int c = 0; c < kNumChannels; ++c) {
        auto mod = createModule(channelModule[static_cast<size_t>(c)]);
        const int np = mod ? mod->numParams() : 0;
        for (int i = 0; i < 16; ++i) {
            if (mod && i < np)
                channelParam[static_cast<size_t>(c)][static_cast<size_t>(i)] =
                    valueToNorm(mod->params()[i], mod->params()[i].def);
            else
                channelParam[static_cast<size_t>(c)][static_cast<size_t>(i)] = 0.5;
        }
    }
    // Arpeggiator defaults per channel: ARP=OFF, MODE=UP, RATE=1/4, OCT=1,
    // GATE=0.5, SWING=0.5, VEL=KEY, BPM=120.
    constexpr double kArpDef[8] = {0.0, 0.0, 0.25, 0.0, 0.444, 0.0, 0.0, 0.4};
    for (auto& a : channelArp) {
        for (int i = 0; i < 8; ++i) a[static_cast<size_t>(i)] = kArpDef[i];
    }
    // LFO defaults: DEST=0, WAVE=0, SPD=0.5, MULT=3/7, FADE=0.5, PHASE=0, MODE=0, DEPTH=0.5.
    constexpr double kLfoDef[8] = {0.0, 0.0, 0.5, 3.0 / 7.0, 0.5, 0.0, 0.0, 0.5};
    for (auto& lfo : channelLfo)
        for (int i = 0; i < 24; ++i) lfo[static_cast<size_t>(i)] = kLfoDef[i % 8];
    for (int c = 0; c < kNumChannels; ++c) {
        auto mod = createModule(channelModule[static_cast<size_t>(c)]);
        for (int i = 0; i < 8; ++i) {
            if (mod && i < mod->numConfigParams()) {
                channelConfigParam[static_cast<size_t>(c)][static_cast<size_t>(i)] =
                    valueToNorm(mod->configParams()[i], mod->configParams()[i].def);
            } else {
                channelConfigParam[static_cast<size_t>(c)][static_cast<size_t>(i)] = 0.5;
            }
        }
    }
    lfoCcLock = false;
    for (auto& c : customCcMap) c.fill(-1);
    channelGain.fill(1.0);
    channelPan.fill(0.0);
    channelSendDelay.fill(0.0);
    channelSendReverb.fill(0.0);

    trackGain.fill(1.0);
    trackPan.fill(0.0);
    trackLow.fill(0.0);
    trackMid.fill(0.0);
    trackHigh.fill(0.0);
    trackDrive.fill(0.0);
    trackSendDelay.fill(0.0);
    trackSendReverb.fill(0.0);
    trackFxType.fill(0);

    // Initialize per-track Drop-In FX params to the musical defaults of their
    // type instead of all zeros (which would silence OUTPUT/MIX).
    for (int t = 0; t < kNumTracks; ++t) {
        auto specs = TrackInsert::paramSpecs(trackInsertType[static_cast<size_t>(t)]);
        for (int i = 0; i < 8; ++i)
            trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(i)] =
                valueToNorm(specs[static_cast<size_t>(i)], specs[static_cast<size_t>(i)].def);
    }
    trackInsertBypass.fill(false);
    delayDivision = 0.5;
    delayFeedback = 0.35;
    delayDamping = 0.4;
    delayMix = 0.3;
    delayType = 0;
    reverbSize = 0.75;
    reverbDecay = 0.75;
    reverbDamping = 0.4;
    reverbMix = 0.25;
    reverbType = 0;
    currentProjectName.clear();
    activePerfSetName = "DEFAULT";
    trackUserMute.fill(false);
    trackUserSolo.fill(false);
    for (auto& pat : channelPatterns) {
        pat.numSteps = kDefaultPatternSteps;
        pat.clear();
    }
}

}  // namespace expander