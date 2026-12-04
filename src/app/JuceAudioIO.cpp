#include "JuceAudioIO.h"

#include <algorithm>
#include <cstdio>

namespace expander {

JuceAudioIO::JuceAudioIO() = default;
JuceAudioIO::~JuceAudioIO() { stop(); }

std::vector<std::string> JuceAudioIO::outputDevices() {
    std::vector<std::string> names;
    const auto& types = deviceManager_.getAvailableDeviceTypes();
    for (const auto* type : types) {
        if (type == nullptr) continue;
        for (const auto& n : type->getDeviceNames())
            names.push_back(n.toStdString());
    }
    return names;
}

void JuceAudioIO::setOutputDevice(const std::string& name) {
    selectedDevice_ = name;
    if (deviceManager_.getCurrentAudioDevice() == nullptr) return;
    juce::AudioDeviceManager::AudioDeviceSetup setup = deviceManager_.getAudioDeviceSetup();
    setup.outputDeviceName = juce::String(name);
    deviceManager_.setAudioDeviceSetup(setup, true);
}

bool JuceAudioIO::start(AudioEngine& engine, MidiRingBuffer& midi, const AudioConfig& cfg) {
    engine_ = &engine;
    midi_ = &midi;
    detected_ = (cfg.forcedMode == DeviceMode::DT1) ? DeviceProfile::forMode(DeviceMode::DT1)
                                                    : DeviceProfile::forMode(DeviceMode::DT2);

    deviceManager_.initialise(2, 2, nullptr, true,
                              selectedDevice_.empty() ? juce::String() : juce::String(selectedDevice_),
                              nullptr);
    auto* dev = deviceManager_.getCurrentAudioDevice();
    if (dev == nullptr) {
        std::fprintf(stderr, "[expander] JuceAudioIO: no audio device available\n");
        return false;
    }
    sr_ = dev->getCurrentSampleRate();
    block_ = dev->getCurrentBufferSizeSamples();
    deviceManager_.addAudioCallback(this);

    const int nTracks = detected_.trackInputs;
    trackPtrs_.assign(static_cast<size_t>(2 * nTracks), nullptr);
    trackPortNames_.clear();
    for (int t = 0; t < nTracks; ++t) {
        trackPortNames_.push_back("TRK" + std::to_string(t + 1) + " L");
        trackPortNames_.push_back("TRK" + std::to_string(t + 1) + " R");
    }
    outL_.assign(static_cast<size_t>(block_), 0.0f);
    outR_.assign(static_cast<size_t>(block_), 0.0f);
    usbL_.assign(static_cast<size_t>(block_), 0.0f);
    usbR_.assign(static_cast<size_t>(block_), 0.0f);
    engine.prepare(sr_, block_);
    std::fprintf(stderr, "[expander] JuceAudioIO: %s @ %g Hz, block %d\n",
                 dev->getName().toRawUTF8(), sr_, block_);
    return true;
}

void JuceAudioIO::stop() {
    deviceManager_.removeAudioCallback(this);
    deviceManager_.closeAudioDevice();
}

void JuceAudioIO::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    if (device == nullptr) return;
    sr_ = device->getCurrentSampleRate();
    block_ = device->getCurrentBufferSizeSamples();
    outL_.assign(static_cast<size_t>(block_), 0.0f);
    outR_.assign(static_cast<size_t>(block_), 0.0f);
    usbL_.assign(static_cast<size_t>(block_), 0.0f);
    usbR_.assign(static_cast<size_t>(block_), 0.0f);
    if (engine_ != nullptr) engine_->prepare(sr_, block_);
}

void JuceAudioIO::audioDeviceStopped() {}

void JuceAudioIO::audioDeviceIOCallbackWithContext(const float* const* inputChannelData, int numInputChannels,
                                                   float* const* outputChannelData, int numOutputChannels,
                                                   int numSamples,
                                                   const juce::AudioIODeviceCallbackContext& context) {
    (void)context;
    if (engine_ == nullptr) {
        if (outputChannelData != nullptr)
            for (int c = 0; c < numOutputChannels; ++c)
                if (outputChannelData[c] != nullptr)
                    std::fill(outputChannelData[c], outputChannelData[c] + numSamples, 0.0f);
        return;
    }
    const int nTracks = detected_.trackInputs;
    for (int i = 0; i < 2 * nTracks; ++i) trackPtrs_[static_cast<size_t>(i)] = nullptr;
    for (int c = 0; c < numInputChannels && c < 2 * nTracks; ++c)
        trackPtrs_[static_cast<size_t>(c)] = const_cast<float*>(inputChannelData[c]);

    MidiEvent evs[256];
    const int nEv = (midi_ != nullptr) ? midi_->pop(evs, 256) : 0;
    engine_->render(trackPtrs_.data(), evs, nEv, outL_.data(), outR_.data(),
                    usbL_.data(), usbR_.data(), numSamples);

    if (outputChannelData != nullptr) {
        for (int c = 0; c < numOutputChannels; ++c) {
            float* dst = outputChannelData[c];
            if (dst == nullptr) continue;
            if (c == 0) std::copy(outL_.begin(), outL_.begin() + numSamples, dst);
            else if (c == 1) std::copy(outR_.begin(), outR_.begin() + numSamples, dst);
            else std::fill(dst, dst + numSamples, 0.0f);
        }
    }
}

}  // namespace expander