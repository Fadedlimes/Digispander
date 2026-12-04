#pragma once

#include <array>
#include <string>

#include "DeviceProfile.h"

namespace expander {

struct Session {
    DeviceProfile profile;
    int ccBank = 1;  // 0 = CC 16-31, 1 = CC 70-85 (Digitakt II stock default)

    std::array<std::string, kNumChannels> channelModule;
    std::array<std::array<double, 16>, kNumChannels> channelParam{};
    std::array<std::array<double, 8>, kNumChannels> channelArp{};  // Page-C arpeggiator
    std::array<std::array<int, 16>, kNumChannels> customCcMap{};  // MIDI-learn CC per slot (-1 = default)
    std::array<double, kNumChannels> channelGain{};
    std::array<double, kNumChannels> channelPan{};
    std::array<double, kNumChannels> channelSendDelay{};
    std::array<double, kNumChannels> channelSendReverb{};

    std::array<double, kNumTracks> trackGain{};
    std::array<double, kNumTracks> trackPan{};
    std::array<double, kNumTracks> trackLow{};
    std::array<double, kNumTracks> trackMid{};
    std::array<double, kNumTracks> trackHigh{};
    std::array<double, kNumTracks> trackDrive{};
    std::array<double, kNumTracks> trackSendDelay{};
    std::array<double, kNumTracks> trackSendReverb{};

    double delayBpm = 120.0;
    double delayDivision = 0.5;
    double delayFeedback = 0.35;
    double delayMix = 0.3;
    double reverbSize = 0.75;
    double reverbDecay = 0.75;
    double reverbMix = 0.25;
    double masterThreshold = -18.0;
    double masterRatio = 4.0;
    double masterAttack = 10.0;
    double masterRelease = 100.0;
    double masterMakeup = 0.0;
    double masterGain = 0.0;
    int masterScSource = 0;      // 0=MAIN, 1..16=TRK, 17..32=CH
    double masterScHpf = 0.0;    // Hz
    double masterCompMix = 1.0;
    bool usbSend = true;
    std::string audioDevice;   // empty = default; JuceAudioIO output device name
    std::string midiDevice;    // empty = AUTO (Digitakt); "ALL" or a device identifier
    int palette = 0;           // 0..15 presets, 16 = CUSTOM
    std::string customBg = "#0A0E14";
    std::string customFg = "#73D0FF";

    void reset();
};

}  // namespace expander