#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <memory>

#include "AudioEngine.h"

namespace expander {

// Background recorder that drains the AudioEngine's lock-free recording ring
// (AudioEngine::popRecordedFrames) to a 24-bit stereo WAV file on a dedicated
// thread.  All JUCE / file / thread code lives here (src/app) so expander_core
// stays 100% JUCE-free.
class SessionRecorder : private juce::Thread {
public:
    explicit SessionRecorder(AudioEngine& engine, juce::File recordingsDir = {});
    ~SessionRecorder() override;

    // Starts recording.  Returns false (with statusMessage() set) on I/O error.
    bool start();
    void setRecordingsDir(const juce::File& d) { recordingsDir_ = d; }
    // Stops recording, drains the tail, and finalizes a valid WAV header.
    void stop();

    bool isRecording() const;
    double elapsedSeconds() const;
    uint64_t droppedFrames() const;
    juce::File lastRecordedFile() const;
    juce::String statusMessage() const;

    void run() override;

private:
    void writeHeader(juce::FileOutputStream& out, uint32_t dataBytes, uint32_t sampleRate);
    void drainToWriter();

    AudioEngine& engine_;
    juce::File recordingsDir_;
    juce::File lastRecordedFile_;

    mutable juce::CriticalSection statusLock_;
    juce::String statusMessage_;

    std::unique_ptr<juce::FileOutputStream> writer_;
    double recordedSampleRate_ = 48000.0;
    uint64_t framesWritten_ = 0;
};

}  // namespace expander