#pragma once

#include <jack/jack.h>

#include <string>
#include <vector>

#include "AudioBackend.h"
#include "MidiRingBuffer.h"
#include "Session.h"

namespace expander {

class JackAudioIO : public AudioBackend {
public:
    JackAudioIO();
    ~JackAudioIO() override;

    bool start(AudioEngine& engine, MidiRingBuffer& midi, const AudioConfig& cfg) override;
    void stop() override;
    bool active() const override { return client_ != nullptr; }
    double sampleRate() const override { return sr_; }
    int blockSize() const override { return block_; }
    // Engine buffers are prepared for at least this many frames (headroom
    // over the JACK buffer size at open time; PipeWire quanta are dynamic).
    int preparedMaxBlock() const { return preparedMaxBlock_; }
    DeviceProfile detectedProfile() const override { return detected_; }
    const std::vector<std::string>& trackPortNames() const override { return trackPortNames_; }
    unsigned long xruns() const { return xruns_; }
    int connects() const { return connects_; }
    const std::vector<std::string>& connections() const { return connections_; }

private:
    static int processCb(jack_nframes_t nframes, void* arg);
    static int xrunCb(void* arg);
    int process(jack_nframes_t nframes);
    void connectPorts();
    std::vector<std::string> collectClientPorts(const std::string& client, bool output) const;
    DeviceProfile detectProfile(const std::vector<std::string>& outPorts, DeviceMode fallbackMode = DeviceMode::DT2) const;
    bool connectByName(const std::string& from, const std::string& to);

    jack_client_t* client_ = nullptr;
    AudioEngine* engine_ = nullptr;
    MidiRingBuffer* midi_ = nullptr;
    AudioConfig cfg_;
    DeviceProfile detected_;
    std::vector<jack_port_t*> inPorts_;
    std::vector<jack_port_t*> outPorts_;
    std::vector<std::string> trackPortNames_;
    std::vector<MidiEvent> events_;
    double sr_ = 48000.0;
    int block_ = 512;
    int preparedMaxBlock_ = 8192;
    unsigned long xruns_ = 0;
    int connects_ = 0;
    std::vector<std::string> connections_;
};

}  // namespace expander