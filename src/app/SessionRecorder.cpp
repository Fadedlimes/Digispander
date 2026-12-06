#include "SessionRecorder.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "PresetStore.h"

namespace expander {

namespace {

// Clamp a float sample to [-1,1] and encode it as signed 24-bit little-endian.
inline void encode24(uint8_t* dst, float sample) {
    float s = sample;
    if (!(s == s)) s = 0.0f;  // NaN guard
    if (s > 1.0f) s = 1.0f;
    if (s < -1.0f) s = -1.0f;
    const int32_t v = static_cast<int32_t>(std::lround(static_cast<double>(s) * 8388607.0));
    dst[0] = static_cast<uint8_t>(v & 0xFF);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
}

}  // namespace

SessionRecorder::SessionRecorder(AudioEngine& engine, juce::File recordingsDir)
    : juce::Thread("SessionRecorder"), engine_(engine), recordingsDir_(recordingsDir) {}

SessionRecorder::~SessionRecorder() {
    if (isRecording()) stop();
}

void SessionRecorder::writeHeader(juce::FileOutputStream& out, uint32_t dataBytes,
                                  uint32_t sampleRate) {
    const uint16_t channels = 2;
    const uint16_t bits = 24;
    const uint32_t byteRate = sampleRate * channels * (bits / 8);
    const uint16_t blockAlign = static_cast<uint16_t>(channels * (bits / 8));
    const uint32_t riffSize = 36 + dataBytes;

    auto w32 = [&](uint32_t v) {
        out.writeByte(static_cast<char>(v & 0xFF));
        out.writeByte(static_cast<char>((v >> 8) & 0xFF));
        out.writeByte(static_cast<char>((v >> 16) & 0xFF));
        out.writeByte(static_cast<char>((v >> 24) & 0xFF));
    };
    auto w16 = [&](uint16_t v) {
        out.writeByte(static_cast<char>(v & 0xFF));
        out.writeByte(static_cast<char>((v >> 8) & 0xFF));
    };

    out.write("RIFF", 4);
    w32(riffSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    w32(16);  // PCM subchunk size
    w16(1);   // audioFormat = PCM
    w16(channels);
    w32(sampleRate);
    w32(byteRate);
    w16(blockAlign);
    w16(bits);
    out.write("data", 4);
    w32(dataBytes);
}

bool SessionRecorder::start() {
    if (isRecording()) return true;
    // Ensure any leftover thread state is fully joined before restarting.
    if (isThreadRunning()) {
        signalThreadShouldExit();
        notify();
        waitForThreadToExit(3000);
    }

    double sr = engine_.sampleRate();
    if (sr <= 0.0) sr = 48000.0;
    recordedSampleRate_ = sr;

    if (recordingsDir_ == juce::File()) {
        // Save locally in the project (launch) directory -- not a hidden
        // user-data/temp folder.  Override with EXPANDER_RECORDINGS_DIR if set.
        const char* envDir = std::getenv("EXPANDER_RECORDINGS_DIR");
        if (envDir != nullptr && envDir[0] != '\0')
            recordingsDir_ = juce::File(juce::String(envDir));
        else
            recordingsDir_ =
                juce::File::getCurrentWorkingDirectory().getChildFile("recordings");
    }
    if (!recordingsDir_.isDirectory() && !recordingsDir_.createDirectory()) {
        {
            const juce::CriticalSection::ScopedLockType sl(statusLock_);
            statusMessage_ = "ERROR: cannot create " + recordingsDir_.getFullPathName();
        }
        std::fprintf(stderr, "[record] ERROR: cannot create %s\n",
                     recordingsDir_.getFullPathName().toRawUTF8());
        return false;
    }
    std::fprintf(stderr, "[record] saving to %s\n",
                 recordingsDir_.getFullPathName().toRawUTF8());

    const juce::String stamp = juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S");
    juce::File file = recordingsDir_.getChildFile("digispander_" + stamp + ".wav");
    for (int suffix = 2; file.existsAsFile(); ++suffix)
        file = recordingsDir_.getChildFile("digispander_" + stamp + "_" + juce::String(suffix) +
                                           ".wav");

    writer_ = file.createOutputStream();
    if (writer_ == nullptr) {
        {
            const juce::CriticalSection::ScopedLockType sl(statusLock_);
            statusMessage_ = "ERROR: cannot open " + file.getFullPathName();
        }
        return false;
    }

    framesWritten_ = 0;
    writeHeader(*writer_, 0, static_cast<uint32_t>(recordedSampleRate_));

    // STRICT SPSC ORDER: clear while the engine is not recording, then activate,
    // then start the consumer thread.
    engine_.clearRecordingBuffer();
    engine_.setRecordingActive(true);

    {
        const juce::CriticalSection::ScopedLockType sl(statusLock_);
        lastRecordedFile_ = file;
        statusMessage_ = "RECORDING";
    }
    startThread();
    return true;
}

void SessionRecorder::stop() {
    if (!isRecording()) return;

    engine_.setRecordingActive(false);  // FIRST: stop the producer
    signalThreadShouldExit();
    notify();
    waitForThreadToExit(3000);

    drainToWriter();  // tail frames still in the ring

    if (writer_ != nullptr) {
        const uint32_t dataBytes = static_cast<uint32_t>(framesWritten_ * 2 * 3);
        writer_->setPosition(0);
        writeHeader(*writer_, dataBytes, static_cast<uint32_t>(recordedSampleRate_));
        writer_->flush();
        writer_.reset();
    }

    {
        const juce::CriticalSection::ScopedLockType sl(statusLock_);
        statusMessage_ = "SAVED " + lastRecordedFile_.getFileName();
    }
    std::fprintf(stderr, "[record] saved %s\n", lastRecordedFile_.getFullPathName().toRawUTF8());
}

bool SessionRecorder::isRecording() const { return isThreadRunning(); }

double SessionRecorder::elapsedSeconds() const {
    const double sr = (recordedSampleRate_ > 0.0) ? recordedSampleRate_ : 48000.0;
    return static_cast<double>(engine_.recordedFrames()) / sr;
}

uint64_t SessionRecorder::droppedFrames() const { return engine_.droppedRecordFrames(); }

juce::File SessionRecorder::lastRecordedFile() const {
    const juce::CriticalSection::ScopedLockType sl(statusLock_);
    return lastRecordedFile_;
}

juce::String SessionRecorder::statusMessage() const {
    const juce::CriticalSection::ScopedLockType sl(statusLock_);
    return statusMessage_;
}

void SessionRecorder::run() {
    const size_t chunk = 4096;
    std::vector<StereoFrame> scratch(chunk);      // pre-allocated once
    std::vector<uint8_t> bytes(chunk * 2 * 3);    // pre-allocated once

    while (!threadShouldExit()) {
        const size_t n = engine_.popRecordedFrames(scratch.data(), chunk);
        if (n == 0) {
            wait(10);  // wake immediately on stop()
            continue;
        }
        size_t p = 0;
        for (size_t i = 0; i < n; ++i) {
            encode24(bytes.data() + p, scratch[static_cast<size_t>(i)].l);
            p += 3;
            encode24(bytes.data() + p, scratch[static_cast<size_t>(i)].r);
            p += 3;
        }
        if (writer_ != nullptr && writer_->write(bytes.data(), p))
            framesWritten_ += n;
    }
}

void SessionRecorder::drainToWriter() {
    const size_t chunk = 4096;
    std::vector<StereoFrame> scratch(chunk);
    std::vector<uint8_t> bytes(chunk * 2 * 3);

    size_t n = 0;
    while ((n = engine_.popRecordedFrames(scratch.data(), chunk)) > 0) {
        size_t p = 0;
        for (size_t i = 0; i < n; ++i) {
            encode24(bytes.data() + p, scratch[i].l);
            p += 3;
            encode24(bytes.data() + p, scratch[i].r);
            p += 3;
        }
        if (writer_ != nullptr && writer_->write(bytes.data(), p)) framesWritten_ += n;
    }
}

}  // namespace expander