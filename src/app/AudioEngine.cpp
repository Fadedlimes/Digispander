#include "AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ParameterMap.h"

namespace expander {

AudioEngine::AudioEngine() {
    for (auto& p : trackPeak_) p.store(0.0f, std::memory_order_relaxed);
    for (auto& ch : paramMirror_)
        for (auto& p : ch) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& p : fxMirror_) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& p : masterMirror_) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& c : ccMap_) c.fill(-1);
}

AudioEngine::~AudioEngine() = default;

void AudioEngine::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    maxBlock_ = maxBlock;
    dryL_.assign(static_cast<size_t>(maxBlock), 0.0f);
    dryR_.assign(static_cast<size_t>(maxBlock), 0.0f);
    delayInL_.assign(static_cast<size_t>(maxBlock), 0.0f);
    delayInR_.assign(static_cast<size_t>(maxBlock), 0.0f);
    reverbInL_.assign(static_cast<size_t>(maxBlock), 0.0f);
    reverbInR_.assign(static_cast<size_t>(maxBlock), 0.0f);
    trackL_.assign(static_cast<size_t>(maxBlock), 0.0f);
    trackR_.assign(static_cast<size_t>(maxBlock), 0.0f);
    chanL_.assign(static_cast<size_t>(maxBlock), 0.0f);
    chanR_.assign(static_cast<size_t>(maxBlock), 0.0f);
    scBuf_.assign(static_cast<size_t>(maxBlock), 0.0f);
    silent_.assign(static_cast<size_t>(maxBlock), 0.0f);
    chanEvents_.reserve(256);
    arpEvents_.reserve(256);
    workEvents_.reserve(512);
    pendingNoteOffs_.reserve(64);

    for (int i = 0; i < kNumChannels; ++i) {
        channels_[static_cast<size_t>(i)].prepare(sampleRate, maxBlock);
    }
    for (int i = 0; i < kNumTracks; ++i) {
        tracks_[static_cast<size_t>(i)].eq.prepare(sampleRate);
    }
    delay_.prepare(sampleRate, maxBlock);
    reverb_.prepare(sampleRate);
    master_.prepare(sampleRate);
}

void AudioEngine::setModule(int channel, std::unique_ptr<Module> module) {
    if (channel < 0 || channel >= kNumChannels) return;
    // Prepare BEFORE publishing so the audio thread never sees a half-initialised module.
    if (module) module->prepare(sr_, maxBlock_);
    channels_[static_cast<size_t>(channel)].setModule(std::move(module));
}

Module* AudioEngine::module(int channel) {
    if (channel < 0 || channel >= kNumChannels) return nullptr;
    return channels_[static_cast<size_t>(channel)].module();
}

void AudioEngine::setChannelParam(int channel, int index, double norm) {
    if (channel < 0 || channel >= kNumChannels) return;
    channels_[static_cast<size_t>(channel)].setParam(index, norm);
}

void AudioEngine::setChannelArpParam(int channel, int index, double norm) {
    if (channel < 0 || channel >= kNumChannels) return;
    channels_[static_cast<size_t>(channel)].setArpParam(index, norm);
    paramMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)]
        .store(static_cast<float>(norm), std::memory_order_relaxed);
}

void AudioEngine::setChannelGain(int channel, double g) {
    if (channel < 0 || channel >= kNumChannels) return;
    channels_[static_cast<size_t>(channel)].setGain(g);
}

void AudioEngine::setChannelPan(int channel, double p) {
    if (channel < 0 || channel >= kNumChannels) return;
    channels_[static_cast<size_t>(channel)].setPan(p);
}

void AudioEngine::setChannelSendDelay(int channel, double s) {
    if (channel < 0 || channel >= kNumChannels) return;
    channels_[static_cast<size_t>(channel)].setSendDelay(s);
}

void AudioEngine::setChannelSendReverb(int channel, double s) {
    if (channel < 0 || channel >= kNumChannels) return;
    channels_[static_cast<size_t>(channel)].setSendReverb(s);
}

void AudioEngine::setTrackGain(int track, double g) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].gain = g;
}

void AudioEngine::setTrackPan(int track, double p) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].pan = std::clamp(p, -1.0, 1.0);
}

void AudioEngine::setTrackLow(int track, double db) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].eq.setLow(db);
}

void AudioEngine::setTrackMid(int track, double db) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].eq.setMid(db);
}

void AudioEngine::setTrackHigh(int track, double db) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].eq.setHigh(db);
}

void AudioEngine::setTrackDrive(int track, double amount) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].drive.setAmount(amount);
}

void AudioEngine::setTrackSendDelay(int track, double s) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].sendDelay = s;
}

void AudioEngine::setTrackSendReverb(int track, double s) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].sendReverb = s;
}

void AudioEngine::setDelayTempo(double bpm) { delay_.setTempo(bpm); }
void AudioEngine::setDelayDivision(double d) { delay_.setDivision(d); }
void AudioEngine::setDelayFeedback(double f) { delay_.setFeedback(f); }
void AudioEngine::setDelayMix(double m) { delay_.setMix(m); }
void AudioEngine::setReverbSize(double s) { reverb_.setSize(s); }
void AudioEngine::setReverbDecay(double d) { reverb_.setDecay(d); }
void AudioEngine::setReverbMix(double m) { reverb_.setMix(m); }
void AudioEngine::setMasterThreshold(double db) { master_.setThreshold(db); }
void AudioEngine::setMasterRatio(double r) { master_.setRatio(r); }
void AudioEngine::setMasterAttack(double ms) { master_.setAttack(ms); }
void AudioEngine::setMasterRelease(double ms) { master_.setRelease(ms); }
void AudioEngine::setMasterMakeup(double db) { master_.setMakeup(db); }

void AudioEngine::setMasterGain(double db) {
    masterGain_ = std::pow(10.0, db / 20.0);
}

void AudioEngine::setMasterScSource(int s) {
    masterScSource_.store(std::clamp(s, 0, 2 * kNumTracks), std::memory_order_relaxed);
}
void AudioEngine::setMasterScHpf(double hz) { master_.setScHpf(hz); }
void AudioEngine::setMasterCompMix(double m) { master_.setMix(m); }

void AudioEngine::render(float* const* trackInputs, const MidiEvent* midi, int nMidi,
                         float* outLocalL, float* outLocalR,
                          float* outUsbL, float* outUsbR, int frames) {
    if (frames <= 0) return;
    if (static_cast<size_t>(frames) > dryL_.size()) {
        static bool warned = false;
        if (!warned) { warned = true; std::fprintf(stderr, "[expander] block %d > maxBlock %zu (buffers not prepared?)\n", frames, dryL_.size()); }
        return;
    }
    std::fill(dryL_.begin(), dryL_.begin() + frames, 0.0f);
    std::fill(dryR_.begin(), dryR_.begin() + frames, 0.0f);
    std::fill(delayInL_.begin(), delayInL_.begin() + frames, 0.0f);
    std::fill(delayInR_.begin(), delayInR_.begin() + frames, 0.0f);
    std::fill(reverbInL_.begin(), reverbInL_.begin() + frames, 0.0f);
    std::fill(reverbInR_.begin(), reverbInR_.begin() + frames, 0.0f);

    // Merge deferred NoteOffs with this block's events, then defer any NoteOff
    // whose NoteOn is in the SAME block (min gate hold so short notes always fire).
    workEvents_.clear();
    for (const auto& e : pendingNoteOffs_) workEvents_.push_back(e);
    for (int i = 0; i < nMidi; ++i) workEvents_.push_back(midi[i]);
    pendingNoteOffs_.clear();
    size_t w = 0;
    for (size_t i = 0; i < workEvents_.size(); ++i) {
        const MidiEvent& e = workEvents_[i];
        if (e.type == MidiEvent::NoteOff) {
            bool hasOn = false;
            for (const auto& o : workEvents_) {
                if (o.type == MidiEvent::NoteOn && o.channel == e.channel && o.a == e.a && o.b > 0) { hasOn = true; break; }
            }
            if (hasOn) { pendingNoteOffs_.push_back(e); continue; }
        }
        workEvents_[w++] = e;
    }
    workEvents_.resize(w);
    const int nEv = static_cast<int>(workEvents_.size());

    // If a channel's granular module taps track N, mute that track's dry pass-through.
    std::array<bool, kNumTracks> trackMute{};
    for (int c = 0; c < profile_.activeChannels; ++c) {
        Module* m = channels_[static_cast<size_t>(c)].module();
        if (m != nullptr) {
            const int src = m->audioSourceTrack();
            if (src >= 1 && src <= kNumTracks) trackMute[static_cast<size_t>(src - 1)] = true;
        }
    }

    // Digitakt tracks: gain/pan -> EQ -> drive -> dry + sends
    const bool stereo = profile_.stereoTracks;
    const int nTracks = profile_.trackInputs;
    for (int t = 0; t < nTracks; ++t) {
        if (trackMute[static_cast<size_t>(t)]) {
            trackPeak_[static_cast<size_t>(t)].store(0.0f, std::memory_order_relaxed);
            continue;  // tapped by granular: keep pre-fader audio in ctx, drop dry
        }
        TrackFx& fx = tracks_[static_cast<size_t>(t)];
        const float* inL = trackInputs[stereo ? 2 * t : t];
        const float* inR = stereo ? trackInputs[2 * t + 1] : trackInputs[t];
        const double p = fx.pan;
        const double gl = fx.gain * std::sqrt(0.5 * (1.0 - p));
        const double gr = fx.gain * std::sqrt(0.5 * (1.0 + p));
        float peak = 0.0f;
        if (inL == nullptr) inL = silent_.data();  // profile may exceed real ports
        if (inR == nullptr) inR = inL;
        for (int i = 0; i < frames; ++i) {
            trackL_[static_cast<size_t>(i)] = static_cast<float>(inL[i] * gl);
            trackR_[static_cast<size_t>(i)] = static_cast<float>(inR[i] * gr);
            peak = std::max(peak, std::fabs(inL[i]));
        }
        trackPeak_[static_cast<size_t>(t)].store(peak, std::memory_order_relaxed);
        fx.eq.process(trackL_.data(), trackR_.data(), frames);
        fx.drive.process(trackL_.data(), trackR_.data(), frames);
        for (int i = 0; i < frames; ++i) {
            const double l = trackL_[static_cast<size_t>(i)];
            const double r = trackR_[static_cast<size_t>(i)];
            dryL_[static_cast<size_t>(i)] += static_cast<float>(l);
            dryR_[static_cast<size_t>(i)] += static_cast<float>(r);
            delayInL_[static_cast<size_t>(i)] += static_cast<float>(l * fx.sendDelay);
            delayInR_[static_cast<size_t>(i)] += static_cast<float>(r * fx.sendDelay);
            reverbInL_[static_cast<size_t>(i)] += static_cast<float>(l * fx.sendReverb);
            reverbInR_[static_cast<size_t>(i)] += static_cast<float>(r * fx.sendReverb);
        }
    }

    // Synth channels (only the active ones for this profile)
    const int nChannels = profile_.activeChannels;
    if (verbose_ && nEv > 0) {
        std::fprintf(stderr, "[engine] popped %d MIDI event(s) this block\n", nEv);
        for (int e = 0; e < nEv; ++e) {
            std::fprintf(stderr, "[engine]   ev ch=%d a=%d b=%d val=%.3f\n",
                         workEvents_[e].channel + 1, workEvents_[e].a, workEvents_[e].b, workEvents_[e].value);
        }
    }
    const int scSrc = masterScSource_.load(std::memory_order_relaxed);  // 0=MAIN,1..16=TRK,17..32=CH
    for (int c = 0; c < nChannels; ++c) {
        Channel& ch = channels_[static_cast<size_t>(c)];
        // Hold a shared_ptr for the whole block so a concurrent setModule() on the
        // message thread cannot free the module mid-render (use-after-free guard).
        auto mod = ch.modulePtr();
        if (!mod) {
            continue;
        }
        chanEvents_.clear();
        unsigned int notes = 0;
        bool allNotesOff = false;
        const int rx = midiRx_.load(std::memory_order_relaxed);
        for (int e = 0; e < nEv; ++e) {
            const bool match = (rx == 0) || (workEvents_[e].channel + 1 == rx);
            if (workEvents_[e].channel == c && match) {
                chanEvents_.push_back(workEvents_[e]);
                if (workEvents_[e].type == MidiEvent::CC && workEvents_[e].a == 123) allNotesOff = true;
                if (workEvents_[e].type == MidiEvent::NoteOn && workEvents_[e].b > 0) {
                    ++notes;
                    lastActiveChannel_.store(c, std::memory_order_relaxed);
                }
            }
        }
        if (notes > 0) noteOnCount_.fetch_add(notes, std::memory_order_relaxed);
        if (allNotesOff) ch.reset();  // clears arp + module (no stuck notes)
        Module::ProcessContext ctx;
        ctx.tracks = trackInputs;
        ctx.numTracks = kNumTracks;
        ctx.stereo = stereo;
        ctx.extL = nullptr;
        ctx.extR = nullptr;
        ctx.mainL = nullptr;
        ctx.mainR = nullptr;
        // Flow this channel's NoteOn/NoteOff through the Arpeggiator (when the module
        // supports it and ARP != OFF), then render the generated events. This is the
        // live path — Channel::process is NOT used here.
        if (mod->supportsArp()) {
            const int m = ch.arpProcess(chanEvents_.data(), static_cast<int>(chanEvents_.size()),
                                         arpEvents_.data(), static_cast<int>(arpEvents_.capacity()), frames);
            mod->processCtx(ctx, arpEvents_.data(), m, chanL_.data(), chanR_.data(), frames);
        } else {
            mod->processCtx(ctx, chanEvents_.data(), static_cast<int>(chanEvents_.size()),
                            chanL_.data(), chanR_.data(), frames);
        }
        // Sanitize module output (guards against a bad .so plugin).
        for (int i = 0; i < frames; ++i) {
            if (!std::isfinite(chanL_[static_cast<size_t>(i)])) chanL_[static_cast<size_t>(i)] = 0.0f;
            if (!std::isfinite(chanR_[static_cast<size_t>(i)])) chanR_[static_cast<size_t>(i)] = 0.0f;
        }
        // Route synth output through this channel's TrackFx insert (gain/pan + EQ + drive).
        TrackFx& cfx = tracks_[static_cast<size_t>(c)];
        {
            const double p = cfx.pan;
            const double gl = cfx.gain * std::sqrt(0.5 * (1.0 - p));
            const double gr = cfx.gain * std::sqrt(0.5 * (1.0 + p));
            for (int i = 0; i < frames; ++i) {
                chanL_[static_cast<size_t>(i)] = static_cast<float>(chanL_[static_cast<size_t>(i)] * gl);
                chanR_[static_cast<size_t>(i)] = static_cast<float>(chanR_[static_cast<size_t>(i)] * gr);
            }
        }
        cfx.eq.process(chanL_.data(), chanR_.data(), frames);
        cfx.drive.process(chanL_.data(), chanR_.data(), frames);
        // Capture this channel's output if it is the selected sidechain source (CH1..16).
        if (scSrc >= 17 && scSrc - 17 == c) {
            for (int i = 0; i < frames; ++i)
                scBuf_[static_cast<size_t>(i)] = static_cast<float>(0.5 * (chanL_[static_cast<size_t>(i)] + chanR_[static_cast<size_t>(i)]));
        }
        const double sd = ch.sendDelay() + cfx.sendDelay;
        const double sr = ch.sendReverb() + cfx.sendReverb;
        for (int i = 0; i < frames; ++i) {
            const double l = chanL_[static_cast<size_t>(i)];
            const double r = chanR_[static_cast<size_t>(i)];
            dryL_[static_cast<size_t>(i)] += static_cast<float>(l);
            dryR_[static_cast<size_t>(i)] += static_cast<float>(r);
            delayInL_[static_cast<size_t>(i)] += static_cast<float>(l * sd);
            delayInR_[static_cast<size_t>(i)] += static_cast<float>(r * sd);
            reverbInL_[static_cast<size_t>(i)] += static_cast<float>(l * sr);
            reverbInR_[static_cast<size_t>(i)] += static_cast<float>(r * sr);
        }
    }

    // Context-sensitive CC dispatch (SYNTH vs SCREEN/TRK FX/MASTER).
    unsigned int ccTotal = 0;
    for (int e = 0; e < nEv; ++e) {
        if (workEvents_[e].type == MidiEvent::CC) {
            ++ccTotal;
            dispatchCc(workEvents_[e]);
        }
    }
    if (ccTotal > 0) ccCount_.fetch_add(ccTotal, std::memory_order_relaxed);

    // Shared sends
    delay_.process(delayInL_.data(), delayInR_.data(), frames);
    reverb_.process(reverbInL_.data(), reverbInR_.data(), frames);
    for (int i = 0; i < frames; ++i) {
        dryL_[static_cast<size_t>(i)] = static_cast<float>(dryL_[static_cast<size_t>(i)] + delayInL_[static_cast<size_t>(i)] + reverbInL_[static_cast<size_t>(i)]);
        dryR_[static_cast<size_t>(i)] = static_cast<float>(dryR_[static_cast<size_t>(i)] + delayInR_[static_cast<size_t>(i)] + reverbInR_[static_cast<size_t>(i)]);
    }

    // Build the master sidechain detector (MAIN or a TRK source); CH was captured above.
    if (scSrc == 0) {
        for (int i = 0; i < frames; ++i)
            scBuf_[static_cast<size_t>(i)] = static_cast<float>(0.5 * (dryL_[static_cast<size_t>(i)] + dryR_[static_cast<size_t>(i)]));
    } else if (scSrc >= 1 && scSrc <= kNumTracks) {
        const int t = scSrc - 1;
        const float* inL = trackInputs[stereo ? 2 * t : t];
        const float* inR = stereo ? trackInputs[2 * t + 1] : trackInputs[t];
        if (inL == nullptr) inL = silent_.data();
        if (inR == nullptr) inR = inL;
        for (int i = 0; i < frames; ++i)
            scBuf_[static_cast<size_t>(i)] = static_cast<float>(0.5 * (inL[i] + inR[i]));
    }

    // Master compressor + gain
    master_.processSidechain(dryL_.data(), dryR_.data(), scBuf_.data(), frames);
    const double mg = masterGain_;
    float masterPk = 0.0f;
    for (int i = 0; i < frames; ++i) {
        double l = dryL_[static_cast<size_t>(i)] * mg;
        double r = dryR_[static_cast<size_t>(i)] * mg;
        // Global NaN/Inf guard + soft safety ceiling so one bad module can't poison the bus.
        if (!std::isfinite(l)) { l = 0.0; master_.reset(); }
        if (!std::isfinite(r)) { r = 0.0; master_.reset(); }
        l = std::tanh(l);
        r = std::tanh(r);
        masterPk = std::max(masterPk, static_cast<float>(std::max(std::fabs(l), std::fabs(r))));
        outLocalL[i] = static_cast<float>(l);
        outLocalR[i] = static_cast<float>(r);
        if (usbSend_) {
            outUsbL[i] = static_cast<float>(l);
            outUsbR[i] = static_cast<float>(r);
        } else {
            outUsbL[i] = 0.0f;
            outUsbR[i] = 0.0f;
        }
    }
    masterPeak_.store(masterPk, std::memory_order_relaxed);
    compGR_.store(master_.gainReduction(), std::memory_order_relaxed);
}

float AudioEngine::trackPeak(int track) const {
    if (track < 0 || track >= kNumTracks) return 0.0f;
    return trackPeak_[static_cast<size_t>(track)].load(std::memory_order_relaxed);
}

float AudioEngine::masterPeak() const { return masterPeak_.load(std::memory_order_relaxed); }
float AudioEngine::compGainReduction() const { return compGR_.load(std::memory_order_relaxed); }
unsigned int AudioEngine::noteOnCount() const { return noteOnCount_.load(std::memory_order_relaxed); }
unsigned int AudioEngine::ccCount() const { return ccCount_.load(std::memory_order_relaxed); }

float AudioEngine::paramMirror(int channel, int index) const {
    if (channel < 0 || channel >= kNumChannels || index < 0 || index >= 16) return -1.0f;
    return paramMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)]
        .load(std::memory_order_relaxed);
}

void AudioEngine::setParamMirror(int channel, int index, float v) {
    if (channel < 0 || channel >= kNumChannels || index < 0 || index >= 16) return;
    paramMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)]
        .store(v, std::memory_order_relaxed);
}

float AudioEngine::fxMirror(int index) const {
    if (index < 0 || index >= 8) return -1.0f;
    return fxMirror_[static_cast<size_t>(index)].load(std::memory_order_relaxed);
}

void AudioEngine::setSlotCc(int channel, int slot, int cc) {
    if (channel < 0 || channel >= kNumChannels || slot < 0 || slot >= 16) return;
    ccMap_[static_cast<size_t>(channel)][static_cast<size_t>(slot)] = cc;
}

int AudioEngine::slotCc(int channel, int slot) const {
    if (channel < 0 || channel >= kNumChannels || slot < 0 || slot >= 16) return -1;
    return ccMap_[static_cast<size_t>(channel)][static_cast<size_t>(slot)];
}

float AudioEngine::masterMirror(int index) const {
    if (index < 0 || index >= 16) return -1.0f;
    return masterMirror_[static_cast<size_t>(index)].load(std::memory_order_relaxed);
}

void AudioEngine::applyTrackParam(int slot, double n) {
    if (slot < 0 || slot >= 8) return;
    const int t = focusTrack_.load(std::memory_order_relaxed);
    switch (slot) {
        case 0: setTrackGain(t, n * 2.0); break;
        case 1: setTrackLow(t, n * 48.0 - 24.0); break;
        case 2: setTrackMid(t, n * 48.0 - 24.0); break;
        case 3: setTrackHigh(t, n * 48.0 - 24.0); break;
        case 4: setTrackDrive(t, n); break;
        case 5: setTrackSendDelay(t, n); break;
        case 6: setTrackSendReverb(t, n); break;
        case 7: setTrackPan(t, n * 2.0 - 1.0); break;
    }
    fxMirror_[static_cast<size_t>(slot)].store(static_cast<float>(n), std::memory_order_relaxed);
}

void AudioEngine::applyMasterParam(int slot, double n) {
    if (slot < 0 || slot >= 16) return;
    switch (slot) {
        case 0: setDelayDivision(n * 2.0); break;
        case 1: setDelayFeedback(n * 0.95); break;
        case 2: setDelayMix(n); break;
        case 3: setReverbSize(n); break;
        case 4: setReverbMix(n); break;
        case 5: setMasterThreshold(n * 60.0 - 60.0); break;
        case 6: setMasterRatio(1.0 + n * 19.0); break;
        case 7: setMasterGain(n * 48.0 - 24.0); break;
        // Page B: sidechain + remaining comp controls.
        case 8: setMasterScSource(static_cast<int>(std::round(n * 32.0))); break;  // 0..32
        case 9: setMasterAttack(0.1 + n * 499.9); break;                          // 0.1..500ms
        case 10: setMasterRelease(1.0 + n * 1999.0); break;                       // 1..2000ms
        case 11: setMasterScHpf(n * 2000.0); break;                               // 0..2000Hz
        case 12: setMasterCompMix(n); break;
        case 13: setMasterThreshold(n * 60.0 - 60.0); break;
        case 14: setMasterRatio(1.0 + n * 19.0); break;
        case 15: setMasterGain(n * 48.0 - 24.0); break;
    }
    masterMirror_[static_cast<size_t>(slot)].store(static_cast<float>(n), std::memory_order_relaxed);
}

void AudioEngine::dispatchCc(const MidiEvent& ev) {
    lastCcNumber_.store(ev.a, std::memory_order_relaxed);
    // Page-Flip CC (default 69): toggle the active channel's SYNTH page A/B.
    if (ev.a == 69) { pageFlipSeq_.fetch_add(1, std::memory_order_relaxed); return; }
    const int focus = ccFocus_.load(std::memory_order_relaxed);
    const int tab = activeTab_.load(std::memory_order_relaxed);
    const int c = ev.channel;
    int bank = ccBank_.load(std::memory_order_relaxed);
    int slot = -1;
    // Custom CC map (MIDI learn) takes precedence for the SYNTH tab.
    if ((tab == 0 || focus == 0) && c >= 0 && c < profile_.activeChannels) {
        for (int s = 0; s < 16; ++s)
            if (ccMap_[static_cast<size_t>(c)][static_cast<size_t>(s)] == ev.a) { slot = s; break; }
    }
    if (slot < 0) {
        slot = ev.a - ccBase(bank);
        if (slot < 0 || slot >= 16) {
            const int other = bank ^ 1;
            const int s2 = ev.a - ccBase(other);
            if (s2 >= 0 && s2 < 16) { bank = other; slot = s2; ccBank_.store(other, std::memory_order_relaxed); }
            else return;
        }
    }
    const double n = static_cast<double>(ev.b) / 127.0;

    // ARP tab (activeTab 1): CC 70-77 (slot 0..7) drive the arpeggiator.
    if (tab == 1) {
        const int c = ev.channel;
        if (c < 0 || c >= profile_.activeChannels) return;
        Module* m = channels_[static_cast<size_t>(c)].module();
        if (m == nullptr || !m->supportsArp() || slot >= 8) return;
        channels_[static_cast<size_t>(c)].setArpParam(slot, n);
        paramMirror_[static_cast<size_t>(c)][static_cast<size_t>(slot)]
            .store(static_cast<float>(n), std::memory_order_relaxed);
        lastActiveChannel_.store(c, std::memory_order_relaxed);
        synthCcChannel_.store(c, std::memory_order_relaxed);
        synthCcSlot_.store(slot, std::memory_order_relaxed);
        synthCcSeq_.fetch_add(1, std::memory_order_relaxed);
        if (verbose_) std::fprintf(stderr, "[cc] ARP ch=%d cc=%d slot=%d val=%.3f\n", c + 1, ev.a, slot, n);
        return;
    }

    if (focus == 0 || tab == 0) {
        // SYNTH: route to the event's channel module (Page A = slot 0..7, Page B = 8..15).
        if (c < 0 || c >= profile_.activeChannels) return;
        Module* m = channels_[static_cast<size_t>(c)].module();
        if (m == nullptr) return;
        if (slot >= m->numParams()) return;
        m->setParam(slot, n);
        paramMirror_[static_cast<size_t>(c)][static_cast<size_t>(slot)]
            .store(static_cast<float>(n), std::memory_order_relaxed);
        lastActiveChannel_.store(c, std::memory_order_relaxed);
        synthCcChannel_.store(c, std::memory_order_relaxed);
        synthCcSlot_.store(slot, std::memory_order_relaxed);
        synthCcSeq_.fetch_add(1, std::memory_order_relaxed);
        if (verbose_) std::fprintf(stderr, "[cc] SYNTH ch=%d cc=%d bank=%d slot=%d val=%.3f\n", c + 1, ev.a, bank, slot, n);
    } else if (tab == 2) {
        applyTrackParam(slot, n);  // TRK FX: slot 0..7
        if (verbose_) std::fprintf(stderr, "[cc] TRKFX cc=%d bank=%d slot=%d val=%.3f\n", ev.a, bank, slot, n);
    } else {
        applyMasterParam(slot, n);  // MASTER: slot 0..15
        if (verbose_) std::fprintf(stderr, "[cc] MASTER cc=%d bank=%d slot=%d val=%.3f\n", ev.a, bank, slot, n);
    }
}

void AudioEngine::reset() {
    for (int i = 0; i < kNumChannels; ++i) {
        channels_[static_cast<size_t>(i)].reset();
    }
    delay_.reset();
    reverb_.reset();
    master_.reset();
}

}  // namespace expander