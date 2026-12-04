#include "Session.h"

namespace expander {

DeviceProfile DeviceProfile::forMode(DeviceMode m) {
    DeviceProfile p;
    p.mode = m;
    if (m == DeviceMode::DT1) {
        p.trackInputs = 8;
        p.activeChannels = 8;
        p.stereoTracks = false;
    }
    return p;
}

const char* DeviceProfile::label() const {
    return (mode == DeviceMode::DT2) ? "DT2 [16]" : "DT1 [8]";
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