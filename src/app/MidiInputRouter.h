#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <cstdint>
#include <memory>

#include "MidiRingBuffer.h"

namespace expander {

class MidiInputRouter : private juce::MidiInputCallback {
public:
    MidiInputRouter();
    ~MidiInputRouter() override;

    static juce::Array<juce::MidiDeviceInfo> availableDevices();

    // Verbose per-message logging (NoteOn/NoteOff/CC) to stderr.
    static void setVerbose(bool v);
    static bool verbose();

    bool start(MidiRingBuffer& ring, const juce::String& identifier);
    void stop();
    bool active() const { return input_ != nullptr || !allInputs_.empty(); }
    const juce::String& openedIdentifier() const { return openedId_; }
    // empty = AUTO (Digitakt); "ALL" = all inputs; else a device identifier.
    void selectDevice(const std::string& identifier);
    std::string selectedDeviceName() const { return selectedName_; }

    // Test hook: dispatch a message through the same path the ALSA callback uses.
    void dispatch(const juce::MidiMessage& m);
    // Test hook: dispatch with an explicit clock timestamp (seconds) — deterministic.
    void dispatchAt(const juce::MidiMessage& m, double nowSeconds);
    // Test hook: bind a ring without opening a real device.
    void bindRing(MidiRingBuffer& ring) { ring_ = &ring; }

private:
    void handleIncomingMidiMessage(juce::MidiInput* source,
                                   const juce::MidiMessage& message) override;

    MidiRingBuffer* ring_ = nullptr;
    std::unique_ptr<juce::MidiInput> input_;
    std::vector<std::unique_ptr<juce::MidiInput>> allInputs_;  // "ALL MIDI INPUTS" mode
    juce::String openedId_;
    std::string deviceId_;
    std::string selectedName_;
    static std::atomic<bool> verbose_;
    std::atomic<int64_t> openMs_{0};  // steady-clock ms when the port opened (CC settle guard)
    int64_t lastClockMs_ = 0;
    double clockIntervalMs_ = 0.0;
};

}  // namespace expander