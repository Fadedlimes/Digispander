#pragma once

#include <array>
#include <string>
#include <vector>

#include "DeviceProfile.h"
#include "TrackSequence.h"

namespace expander {

struct Session {
    DeviceProfile profile;
    int ccBank = 1;  // 0 = CC 16-31, 1 = CC 70-85 (Digitakt II stock default)

    std::array<std::string, kNumChannels> channelModule;
    std::array<std::array<double, 16>, kNumChannels> channelParam{};
    std::array<std::array<double, 8>, kNumChannels> channelArp{};  // Page-C arpeggiator
    std::array<std::array<double, 24>, kNumChannels> channelLfo{};  // tri per-channel LFO
    std::array<std::array<double, 8>, kNumChannels> channelConfigParam{};  // optional config params
    bool lfoCcLock = false;
    std::array<std::array<int, 16>, kNumChannels> customCcMap{};  // MIDI-learn CC per slot (-1 = default)
    std::array<double, kNumChannels> channelGain{};
    std::array<double, kNumChannels> channelPan{};
    std::array<double, kNumChannels> channelSendDelay{};
    std::array<double, kNumChannels> channelSendReverb{};
    std::array<bool, kNumChannels> trackUserMute{};
    std::array<bool, kNumChannels> trackUserSolo{};
    std::array<TrackPattern, kNumChannels> channelPatterns{};

    std::array<double, kNumTracks> trackGain{};
    std::array<double, kNumTracks> trackPan{};
    std::array<double, kNumTracks> trackLow{};
    std::array<double, kNumTracks> trackMid{};
    std::array<double, kNumTracks> trackHigh{};
    std::array<double, kNumTracks> trackDrive{};
    std::array<double, kNumTracks> trackSendDelay{};
    std::array<double, kNumTracks> trackSendReverb{};
    std::array<int, kNumTracks> trackFxType{};  // per-track insert: 0=SAT,1=CRUSH,2=FOLD
    std::array<int, kNumTracks> trackInsertType{};  // per-track insert type: 0..6

    // Drop-In Track Insert FX (7 types x 8 params, per-track).
    std::array<std::array<double, 8>, kNumTracks> trackInsertParam{};
    std::array<bool, kNumTracks> trackInsertBypass{};

    double delayBpm = 120.0;
    double delayDivision = 0.5;
    bool delayPingPong = true;
    double delayFeedback = 0.35;
    double delayDamping = 0.4;
    double delayMix = 0.3;
    int delayType = 0;  // 0=Clean,1=Tape,2=BBD
    double reverbSize = 0.75;
    double reverbDecay = 0.75;
    double reverbDamping = 0.4;
    double reverbMix = 0.25;
    int reverbType = 0;  // 0=Hall,1=Spring,2=Plate
    double masterThreshold = -18.0;
    double masterRatio = 4.0;
    double masterAttack = 10.0;
    double masterRelease = 100.0;
    double masterMakeup = 0.0;
    double masterGain = 0.0;
    int masterScSource = 0;      // 0=MAIN,1..16=TRK,17..32=CH (bypass)
    double masterScHpf = 0.0;    // Hz
    double masterCompMix = 1.0;
    bool usbSend = true;
    bool ccFocus = true;         // true = CC:SCRN (follow tab), false = CC:SYNT
    bool ccPickup = false;       // false = direct jump (default), true = soft-takeover
    int activeTab = 0;           // 0 TRACKS,1 SYNTH,2 ARP,3 TRK FX,4 MASTER
    int selectedChannel = 0;     // 0..15
    int selectedTrack = 0;       // 0..15
    std::string audioDevice;   // empty = default; JuceAudioIO output device name
    std::string midiDevice;    // empty = AUTO (Digitakt); "ALL" or a device identifier
    int palette = 0;           // 0..15 presets, 16 = CUSTOM
    std::string customBg = "#0A0E14";
    std::string customFg = "#73D0FF";
    std::string recordingsDir;
    std::string wavetablesDir;
    std::string strataUserWav;
    std::string currentProjectName;
    std::string activePerfSetName = "DEFAULT";

    // Visualizer selection + random queue.
    std::string vizId = "gol";
    bool vizAutoQueue = false;
    int vizIntervalSec = 15;
    std::vector<std::string> vizQueue;

    void reset();
};

}  // namespace expander