#pragma once

#include <string>
#include <vector>

#include "AudioEngine.h"
#include "DeviceProfile.h"
#include "MidiRingBuffer.h"

namespace expander {

// Platform-agnostic audio I/O configuration.
struct AudioConfig {
    std::string clientName = "expander";
    std::string overwitchClient = "Digitakt II";
    bool connectLocal = true;
    bool connectUsb = true;
    bool autoConnect = true;
    bool autoDetectProfile = true;
    DeviceMode forcedMode = DeviceMode::DT2;
    bool preferJuce = false;          // force the JUCE backend (no JACK)
    std::string deviceName;           // empty = default output device
};

// Abstract audio backend. JackAudioIO (Linux/Overwitch) and JuceAudioIO
// (macOS/Windows/Overbridge, or generic 2-ch interfaces) both implement this.
class AudioBackend {
public:
    virtual ~AudioBackend() = default;
    virtual bool start(AudioEngine& engine, MidiRingBuffer& midi, const AudioConfig& cfg) = 0;
    virtual void stop() = 0;
    virtual bool active() const = 0;
    virtual double sampleRate() const = 0;
    virtual int blockSize() const = 0;
    virtual DeviceProfile detectedProfile() const = 0;
    virtual const std::vector<std::string>& trackPortNames() const = 0;
    // Populate the 1-bit [AUD] selector list (device names); default = none.
    virtual std::vector<std::string> outputDevices() const { return {}; }
    virtual void setOutputDevice(const std::string&) {}
};

}  // namespace expander