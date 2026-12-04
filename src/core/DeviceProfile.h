#pragma once

namespace expander {

constexpr int kNumTracks = 16;
constexpr int kNumChannels = 16;

enum class DeviceMode { DT2, ST, DT1, DN1, GEN };

struct DeviceProfile {
    DeviceMode mode = DeviceMode::DT2;
    int trackInputs = 16;   // per-track input streams (stereo pairs for DT2/ST/DN1, mono for DT1)
    int activeChannels = 16;
    bool stereoTracks = true;

    static DeviceProfile forMode(DeviceMode m);
    const char* label() const;
};

}  // namespace expander