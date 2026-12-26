#include "JackAudioIO.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace expander {

namespace {
std::string collapseSpaces(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    bool prevSpace = false;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!prevSpace) out.push_back(' ');
            prevSpace = true;
        } else {
            out.push_back(c);
            prevSpace = false;
        }
    }
    return out;
}
bool naturalLess(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (std::isdigit(static_cast<unsigned char>(a[i])) &&
            std::isdigit(static_cast<unsigned char>(b[j]))) {
            long na = 0, nb = 0;
            while (i < a.size() && std::isdigit(static_cast<unsigned char>(a[i]))) {
                na = na * 10 + (a[i] - '0');
                ++i;
            }
            while (j < b.size() && std::isdigit(static_cast<unsigned char>(b[j]))) {
                nb = nb * 10 + (b[j] - '0');
                ++j;
            }
            if (na != nb) return na < nb;
        } else {
            if (a[i] != b[j]) return a[i] < b[j];
            ++i;
            ++j;
        }
    }
    return a.size() < b.size();
}
}  // namespace

JackAudioIO::JackAudioIO() = default;

JackAudioIO::~JackAudioIO() {
    stop();
}

bool JackAudioIO::start(AudioEngine& engine, MidiRingBuffer& midi, const AudioConfig& cfg) {
    engine_ = &engine;
    midi_ = &midi;
    cfg_ = cfg;

    jack_status_t status;
    client_ = jack_client_open(cfg_.clientName.c_str(), JackNullOption, &status);
    if (client_ == nullptr) {
        std::fprintf(stderr, "[expander] failed to open JACK client (status %d)\n", status);
        return false;
    }

    sr_ = jack_get_sample_rate(client_);
    block_ = jack_get_buffer_size(client_);
    jack_set_process_callback(client_, JackAudioIO::processCb, this);
    jack_set_xrun_callback(client_, JackAudioIO::xrunCb, this);

    // Discover Overwitch output port names up front so we can size our inputs.
    std::vector<std::string> owOut = collectClientPorts(cfg_.overwitchClient, true);
    detected_ = cfg_.autoDetectProfile ? detectProfile(owOut, cfg_.forcedMode)
                                       : DeviceProfile::forMode(cfg_.forcedMode);
    trackPortNames_ = owOut;

    const int nIn = detected_.stereoTracks ? detected_.trackInputs * 2 : detected_.trackInputs;
    inPorts_.reserve(static_cast<size_t>(nIn));
    for (int i = 0; i < nIn; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "in_%d", i);
        jack_port_t* p = jack_port_register(client_, name, JACK_DEFAULT_AUDIO_TYPE,
                                            JackPortIsInput, 0);
        if (p == nullptr) {
            std::fprintf(stderr, "[expander] failed to register input port %s\n", name);
            stop();
            return false;
        }
        inPorts_.push_back(p);
    }

    const char* outNames[4] = {"local_L", "local_R", "usb_L", "usb_R"};
    outPorts_.reserve(4);
    for (int i = 0; i < 4; ++i) {
        jack_port_t* p = jack_port_register(client_, outNames[i], JACK_DEFAULT_AUDIO_TYPE,
                                            JackPortIsOutput, 0);
        if (p == nullptr) {
            std::fprintf(stderr, "[expander] failed to register output port %s\n", outNames[i]);
            stop();
            return false;
        }
        outPorts_.push_back(p);
    }

    // Prepare with headroom: PipeWire/JACK quanta are dynamic and can grow
    // well past the buffer size reported at client-open time (e.g. a 1024
    // open followed by 2048-frame callbacks, which previously made
    // AudioEngine::render() discard every block - and every MIDI event in it).
    preparedMaxBlock_ = std::max(block_, 8192);
    engine.prepare(sr_, preparedMaxBlock_);
    engine.setProfile(detected_);
    events_.reserve(4096);  // no allocation on the audio thread afterwards

    if (jack_activate(client_) != 0) {
        std::fprintf(stderr, "[expander] failed to activate JACK client\n");
        stop();
        return false;
    }

    if (cfg_.autoConnect) {
        connectPorts();
    }

    std::fprintf(stderr, "[expander] JACK active: %g Hz, block %d (prepared %d), mode %s, %d track inputs\n",
                 sr_, block_, preparedMaxBlock_, detected_.label(), nIn);
    return true;
}

void JackAudioIO::stop() {
    if (client_ != nullptr) {
        jack_deactivate(client_);
        jack_client_close(client_);
        client_ = nullptr;
    }
    inPorts_.clear();
    outPorts_.clear();
}

std::vector<std::string> JackAudioIO::collectClientPorts(const std::string& client,
                                                         bool output) const {
    std::vector<std::string> result;
    if (client_ == nullptr) {
        return result;
    }
    const char** ports = jack_get_ports(client_, nullptr, nullptr, 0);
    if (ports == nullptr) {
        return result;
    }
    for (int i = 0; ports[i] != nullptr; ++i) {
        std::string full = ports[i];
        const size_t colon = full.find(':');
        if (colon == std::string::npos) continue;
        if (full.substr(0, colon) != client) continue;
        const std::string shortName = full.substr(colon + 1);
        jack_port_t* p = jack_port_by_name(client_, ports[i]);
        if (p == nullptr) continue;
        const bool isOut = jack_port_flags(p) & JackPortIsOutput;
        if (isOut == output) {
            result.push_back(shortName);
        }
    }
    jack_free(ports);
    std::sort(result.begin(), result.end(), naturalLess);
    return result;
}

DeviceProfile JackAudioIO::detectProfile(const std::vector<std::string>& outPorts, DeviceMode fallbackMode) const {
    int trackLines = 0;
    for (const auto& n : outPorts) {
        if (n.rfind("Track", 0) == 0) ++trackLines;
    }
    // DT2 has 32 track lines (16 L/R); DT1 has 8 mono lines.
    if (trackLines >= 16) return DeviceProfile::forMode(DeviceMode::DT2);
    if (trackLines >= 8) return DeviceProfile::forMode(DeviceMode::DT1);
    return DeviceProfile::forMode(fallbackMode);
}

bool JackAudioIO::connectByName(const std::string& from, const std::string& to) {
    if (jack_connect(client_, from.c_str(), to.c_str()) == 0) {
        ++connects_;
        connections_.push_back(from + " -> " + to);
        return true;
    }
    return false;
}

void JackAudioIO::connectPorts() {
    const std::string self = jack_get_client_name(client_);
    // Build a name->port map of Overwitch outputs, then connect by name.
    std::vector<std::string> owOut = collectClientPorts(cfg_.overwitchClient, true);
    auto find = [&](const std::string& name) -> std::string {
        const std::string target = collapseSpaces(name);
        for (const auto& n : owOut) {
            if (collapseSpaces(n) == target) return cfg_.overwitchClient + ":" + n;
        }
        return std::string();
    };

    if (detected_.stereoTracks) {
        for (int t = 0; t < detected_.trackInputs; ++t) {
            char ln[32], rn[32];
            std::snprintf(ln, sizeof(ln), "Track %d L", t + 1);
            std::snprintf(rn, sizeof(rn), "Track %d R", t + 1);
            const std::string fromL = find(ln);
            const std::string fromR = find(rn);
            if (!fromL.empty() && !fromR.empty()) {
                connectByName(fromL, self + ":in_" + std::to_string(2 * t));
                connectByName(fromR, self + ":in_" + std::to_string(2 * t + 1));
            }
        }
    } else {
        for (int t = 0; t < detected_.trackInputs; ++t) {
            char ln[32];
            std::snprintf(ln, sizeof(ln), "Track %d", t + 1);
            const std::string from = find(ln);
            if (!from.empty()) {
                connectByName(from, self + ":in_" + std::to_string(t));
            }
        }
    }

    if (cfg_.connectUsb) {
        std::vector<std::string> owIn = collectClientPorts(cfg_.overwitchClient, false);
        auto findIn = [&](const std::string& name) -> std::string {
            for (const auto& n : owIn) {
                if (n == name) return cfg_.overwitchClient + ":" + n;
            }
            return std::string();
        };
        const std::string inL = findIn("Main L Input");
        const std::string inR = findIn("Main R Input");
        if (!inL.empty()) connectByName(self + ":usb_L", inL);
        if (!inR.empty()) connectByName(self + ":usb_R", inR);
    }

    if (cfg_.connectLocal) {
        const char** sys = jack_get_ports(client_, "playback_*",
                                          JACK_DEFAULT_AUDIO_TYPE,
                                          JackPortIsInput | JackPortIsPhysical);
        if (sys != nullptr && sys[0] != nullptr && sys[1] != nullptr) {
            connectByName(self + ":local_L", sys[0]);
            connectByName(self + ":local_R", sys[1]);
        }
        if (sys != nullptr) {
            jack_free(sys);
        }
    }
}

int JackAudioIO::processCb(jack_nframes_t nframes, void* arg) {
    return static_cast<JackAudioIO*>(arg)->process(nframes);
}

int JackAudioIO::xrunCb(void* arg) {
    auto* self = static_cast<JackAudioIO*>(arg);
    self->xruns_++;
    return 0;
}

int JackAudioIO::process(jack_nframes_t nframes) {
    if (engine_ == nullptr) {
        return 0;
    }
    const int total = static_cast<int>(nframes);
    if (total <= 0) return 0;

    float* in[64] = {};
    for (size_t i = 0; i < inPorts_.size() && i < 64; ++i) {
        in[i] = static_cast<float*>(jack_port_get_buffer(inPorts_[i], nframes));
    }

    float* localL = static_cast<float*>(jack_port_get_buffer(outPorts_[0], nframes));
    float* localR = static_cast<float*>(jack_port_get_buffer(outPorts_[1], nframes));
    float* usbL = static_cast<float*>(jack_port_get_buffer(outPorts_[2], nframes));
    float* usbR = static_cast<float*>(jack_port_get_buffer(outPorts_[3], nframes));

    events_.clear();
    if (midi_ != nullptr) {
        MidiEvent tmp[512];
        int got = midi_->pop(tmp, 512);
        for (int i = 0; i < got; ++i) {
            events_.push_back(tmp[i]);
        }
        // Drain any remaining events so fast CC sweeps never queue up.
        while (got == 512) {
            got = midi_->pop(tmp, 512);
            for (int i = 0; i < got; ++i) events_.push_back(tmp[i]);
        }
    }

    // RT-safe sub-chunking (stack only, never prepare() here): if a future
    // PipeWire quantum ever exceeds preparedMaxBlock_, render in slices of
    // at most preparedMaxBlock_ frames so AudioEngine::render() never sees
    // an oversized block. MIDI events are delivered on the slice matching
    // their sampleOffset (rebased to the slice; clamped into range so no
    // event is ever dropped). Overflow beyond 512 events in one slice is
    // deferred to the next slice (still never dropped at realistic rates).
    const int chunkMax = preparedMaxBlock_ > 0 ? preparedMaxBlock_ : 8192;
    MidiEvent sliceEv[512];
    MidiEvent deferred[512];
    int deferredN = 0;
    for (int pos = 0; pos < total;) {
        const int segLen = std::min(chunkMax, total - pos);
        int cnt = 0;
        int keepFrom = 0;
        while (keepFrom < deferredN && cnt < 512) {
            MidiEvent dEv = deferred[keepFrom++];
            dEv.sampleOffset = std::max(0, dEv.sampleOffset - pos);
            sliceEv[cnt++] = dEv;
        }
        if (keepFrom > 0) {
            for (int d = keepFrom; d < deferredN; ++d) deferred[d - keepFrom] = deferred[d];
            deferredN -= keepFrom;
        }
        for (const auto& e : events_) {
            int dest = e.sampleOffset;
            if (dest < 0) dest = 0;
            if (dest >= total) dest = total - 1;
            if (dest < pos || dest >= pos + segLen) continue;
            MidiEvent copy = e;
            copy.sampleOffset = dest - pos;
            if (cnt < 512) {
                sliceEv[cnt++] = copy;
            } else if (deferredN < 512) {
                copy.sampleOffset = dest;  // absolute; rebased when drained
                deferred[deferredN++] = copy;
            }
        }
        float* adjIn[64] = {};
        for (size_t i = 0; i < inPorts_.size() && i < 64; ++i)
            adjIn[i] = in[i] != nullptr ? in[i] + pos : nullptr;
        engine_->render(adjIn, sliceEv, cnt,
                        localL != nullptr ? localL + pos : nullptr,
                        localR != nullptr ? localR + pos : nullptr,
                        usbL != nullptr ? usbL + pos : nullptr,
                        usbR != nullptr ? usbR + pos : nullptr,
                        segLen);
        pos += segLen;
    }
    return 0;
}

}  // namespace expander