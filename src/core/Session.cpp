#include "Session.h"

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
    for (auto& p : channelParam) {
        p.fill(0.5);
    }
    // Arpeggiator defaults per channel: ARP=OFF, MODE=UP, RATE=1/4, OCT=1,
    // GATE=0.5, SWING=0.5, VEL=KEY, BPM=120.
    constexpr double kArpDef[8] = {0.0, 0.0, 0.25, 0.0, 0.444, 0.0, 0.0, 0.4};
    for (auto& a : channelArp) {
        for (int i = 0; i < 8; ++i) a[static_cast<size_t>(i)] = kArpDef[i];
    }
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
}

}  // namespace expander