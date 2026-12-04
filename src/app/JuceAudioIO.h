#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <string>
#include <vector>

#include "AudioBackend.h"

namespace expander {

// Cross-platform backend using juce::AudioDeviceManager. Default on macOS and
// Windows (Overbridge/CoreAudio/ASIO/WDM) and optional on Linux (--juce-audio).
// Maps available input channels into AudioEngine::trackInputs and supports both
// multi-channel interfaces and plain 2-ch sound cards.
class JuceAudioIO : public AudioBackend, private juce::AudioIODeviceCallback {
public:
    JuceAudioIO();
    ~JuceAudioIO() override;

    bool start(AudioEngine& engine, MidiRingBuffer& midi, const AudioConfig& cfg) override;
    void stop() override;
    bool active() const override { return deviceManager_.getCurrentAudioDevice() != nullptr; }
    double sampleRate() const override { return sr_; }
    int blockSize() const override { return block_; }
    DeviceProfile detectedProfile() const override { return detected_; }
    const std::vector<std::string>& trackPortNames() const override { return trackPortNames_; }
    std::vector<std::string> outputDevices() const override;
    void setOutputDevice(const std::string& name) override;

private:
    void audioDeviceIOCallbackWithContext(const float* const* inputChannelData, int numInputChannels,
                                          float* const* outputChannelData, int numOutputChannels,
                                          int numSamples,
                                          const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    juce::AudioDeviceManager deviceManager_;
    AudioEngine* engine_ = nullptr;
    MidiRingBuffer* midi_ = nullptr;
    DeviceProfile detected_{};
    std::vector<std::string> trackPortNames_;
    std::vector<float> outL_, outR_, usbL_, usbR_;
    std::vector<float*> trackPtrs_;
    double sr_ = 48000.0;
    int block_ = 512;
    std::string selectedDevice_;
};

}  // namespace expander