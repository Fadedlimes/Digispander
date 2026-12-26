#include "AudioEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "ParameterMap.h"
#include "Session.h"
#include "MidiClock.h"

namespace expander {

AudioEngine::AudioEngine() {
    for (auto& p : trackPeak_) p.store(0.0f, std::memory_order_relaxed);
    for (auto& p : synthPeak_) p.store(0.0f, std::memory_order_relaxed);
    for (auto& ch : paramMirror_)
        for (auto& p : ch) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& ch : modParamMirror_)
        for (auto& p : ch) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& ch : arpMirror_)
        for (auto& p : ch) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& ch : configMirror_)
        for (auto& p : ch) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& tr : trackMirror_)
        for (auto& p : tr) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& tr : insertMirror_)
        for (auto& p : tr) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& b : insertBypass_) b.store(false, std::memory_order_relaxed);
    for (auto& ch : lfoMirror_)
        for (auto& p : ch) p.store(-1.0f, std::memory_order_relaxed);
    for (auto& p : masterMirror_) p.store(-1.0f, std::memory_order_relaxed);
    for (int i = 0; i < kNumChannels; ++i) {
        userMute_[static_cast<size_t>(i)].store(false, std::memory_order_relaxed);
        userSolo_[static_cast<size_t>(i)].store(false, std::memory_order_relaxed);
        trackMuteGain_[static_cast<size_t>(i)] = 1.0f;
        chanMuteGain_[static_cast<size_t>(i)] = 1.0f;
    }
    for (auto& c : ccMap_) c.fill(-1);
    // A double-stop recorded before this engine existed must not trip the
    // burst guard on its first block; only transitions seen from now on count.
    lastDoubleStopSeqSeen_ = g_midiClock.doubleStopSeq.load(std::memory_order_relaxed);
}

AudioEngine::~AudioEngine() = default;

void AudioEngine::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    maxBlock_ = maxBlock;
    resetPickupAll();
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
    scBypassL_.assign(static_cast<size_t>(maxBlock), 0.0f);
    scBypassR_.assign(static_cast<size_t>(maxBlock), 0.0f);
    silent_.assign(static_cast<size_t>(maxBlock), 0.0f);
    extMixL_.assign(static_cast<size_t>(maxBlock), 0.0f);
    extMixR_.assign(static_cast<size_t>(maxBlock), 0.0f);
    chanEvents_.reserve(256);
    arpEvents_.resize(256);
    workEvents_.reserve(512);
    pendingNoteOffs_.reserve(64);

    for (int i = 0; i < kNumChannels; ++i) {
        channels_[static_cast<size_t>(i)].prepare(sampleRate, maxBlock);
    }
    for (int i = 0; i < kNumTracks; ++i) {
        tracks_[static_cast<size_t>(i)].eq.prepare(sampleRate);
        tracks_[static_cast<size_t>(i)].insert.prepare(sampleRate);
        tracks_[static_cast<size_t>(i)].synthEq.prepare(sampleRate);
        tracks_[static_cast<size_t>(i)].synthInsert.prepare(sampleRate);
    }
    delay_.prepare(sampleRate, maxBlock);
    delay_.setWetOnly(true);
    reverb_.prepare(sampleRate);
    reverb_.setWetOnly(true);
    master_.prepare(sampleRate);
    sequencer_.prepare(sampleRate);
    for (int i = 0; i < kNumChannels; ++i) { trackMuteGain_[static_cast<size_t>(i)] = 1.0f; chanMuteGain_[static_cast<size_t>(i)] = 1.0f; }
}

void AudioEngine::setModule(int channel, std::unique_ptr<Module> module) {
    if (channel < 0 || channel >= kNumChannels) return;
    // Prepare BEFORE publishing so the audio thread never sees a half-initialised module.
    if (module) module->prepare(sr_, maxBlock_);
    // Seed the UI mirror from the new module's ParamSpec defaults so the knobs
    // agree with the DSP immediately after a module switch.
    if (module) {
        const int np = module->numParams();
        for (int i = 0; i < 16; ++i) {
            const float v = (i < np)
                                ? static_cast<float>(valueToNorm(module->params()[i],
                                                               module->params()[i].def))
                                : -1.0f;
            paramMirror_[static_cast<size_t>(channel)][static_cast<size_t>(i)].store(
                v, std::memory_order_relaxed);
            baseParam_[static_cast<size_t>(channel)][static_cast<size_t>(i)] =
                (i < np) ? static_cast<float>(valueToNorm(module->params()[i], module->params()[i].def)) : 0.5f;
            modParamMirror_[static_cast<size_t>(channel)][static_cast<size_t>(i)].store(
                v, std::memory_order_relaxed);
        }
        const int nc = module->numConfigParams();
        for (int i = 0; i < 8; ++i) {
            const float v = (i < nc)
                                ? static_cast<float>(valueToNorm(module->configParams()[i],
                                                               module->configParams()[i].def))
                                : -1.0f;
            configMirror_[static_cast<size_t>(channel)][static_cast<size_t>(i)].store(
                v, std::memory_order_relaxed);
            if (i < nc) module->setConfigParam(i, v);
        }
    } else {
        for (int i = 0; i < 8; ++i)
            configMirror_[static_cast<size_t>(channel)][static_cast<size_t>(i)].store(-1.0f, std::memory_order_relaxed);
    }
    prevSynthModMask_[static_cast<size_t>(channel)] = 0;
    synthPeak_[static_cast<size_t>(channel)].store(0.0f, std::memory_order_relaxed);
    channels_[static_cast<size_t>(channel)].setModule(std::move(module));
    resetPickupAll();
}

Module* AudioEngine::module(int channel) {
    if (channel < 0 || channel >= kNumChannels) return nullptr;
    return channels_[static_cast<size_t>(channel)].module();
}

void AudioEngine::setChannelParam(int channel, int index, double norm) {
    if (channel < 0 || channel >= kNumChannels) return;
    norm = std::clamp(norm, 0.0, 1.0);
    channels_[static_cast<size_t>(channel)].setParam(index, norm);
    // Keep the UI mirror in lockstep with the DSP for programmatic loads.
    if (index >= 0 && index < 16)
        paramMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)].store(
            static_cast<float>(norm), std::memory_order_relaxed);
    if (index >= 0 && index < 16 && !(prevSynthModMask_[static_cast<size_t>(channel)] & (1u << index)))
        modParamMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)].store(
            static_cast<float>(norm), std::memory_order_relaxed);
    if (index >= 0 && index < 16) paramLatched_[static_cast<size_t>(channel)][static_cast<size_t>(index)] = false;
    if (index >= 0 && index < 16) baseParam_[static_cast<size_t>(channel)][static_cast<size_t>(index)] = static_cast<float>(norm);
}

void AudioEngine::setChannelArpParam(int channel, int index, double norm) {
    if (channel < 0 || channel >= kNumChannels) return;
    norm = std::clamp(norm, 0.0, 1.0);
    channels_[static_cast<size_t>(channel)].setArpParam(index, norm);
    // ARP has its own mirror so it never clobbers SYNTH Page A paramMirror_.
    if (index >= 0 && index < 8)
        arpMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)].store(
            static_cast<float>(norm), std::memory_order_relaxed);
    if (index >= 0 && index < 8) arpLatched_[static_cast<size_t>(channel)][static_cast<size_t>(index)] = false;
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
    tracks_[static_cast<size_t>(track)].synthEq.setLow(db);
}

void AudioEngine::setTrackMid(int track, double db) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].eq.setMid(db);
    tracks_[static_cast<size_t>(track)].synthEq.setMid(db);
}

void AudioEngine::setTrackHigh(int track, double db) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].eq.setHigh(db);
    tracks_[static_cast<size_t>(track)].synthEq.setHigh(db);
}

void AudioEngine::setTrackDrive(int track, double amount) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].insert.setAmount(amount);
    tracks_[static_cast<size_t>(track)].synthInsert.setAmount(amount);
}

void AudioEngine::setTrackFxType(int track, int type) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].insert.setType(type);
    tracks_[static_cast<size_t>(track)].synthInsert.setType(type);
}

int AudioEngine::trackFxType(int track) const {
    if (track < 0 || track >= kNumTracks) return 0;
    return tracks_[static_cast<size_t>(track)].insert.type();
}

void AudioEngine::setTrackInsertType(int track, int type) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].insert.setType(type);
    tracks_[static_cast<size_t>(track)].synthInsert.setType(type);
}

int AudioEngine::trackInsertType(int track) const {
    if (track < 0 || track >= kNumTracks) return 0;
    return tracks_[static_cast<size_t>(track)].insert.type();
}

void AudioEngine::setTrackInsertParam(int track, int slot, double norm) {
    if (track < 0 || track >= kNumTracks) return;
    if (slot < 0 || slot >= 8) return;
    tracks_[static_cast<size_t>(track)].insert.setParam(slot, norm);
    tracks_[static_cast<size_t>(track)].synthInsert.setParam(slot, norm);
    insertMirror_[static_cast<size_t>(track)][static_cast<size_t>(slot)].store(static_cast<float>(norm), std::memory_order_relaxed);
    insertLatched_[static_cast<size_t>(track)][static_cast<size_t>(slot)] = false;
    // Sync INSERT MIX <-> STRIP INS: both control the wet amount.
    if (slot == 7) {
        trackMirror_[static_cast<size_t>(track)][4].store(static_cast<float>(norm), std::memory_order_relaxed);
        baseTrack_[static_cast<size_t>(track)][4] = static_cast<float>(norm);
    }
}

float AudioEngine::insertMirror(int track, int slot) const {
    if (track < 0 || track >= kNumTracks || slot < 0 || slot >= 8) return -1.0f;
    return insertMirror_[static_cast<size_t>(track)][static_cast<size_t>(slot)].load(std::memory_order_relaxed);
}

void AudioEngine::setTrackInsertBypass(int track, bool bypass) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].insert.setBypass(bypass);
    tracks_[static_cast<size_t>(track)].synthInsert.setBypass(bypass);
    insertBypass_[static_cast<size_t>(track)].store(bypass, std::memory_order_relaxed);
}

bool AudioEngine::trackInsertBypass(int track) const {
    if (track < 0 || track >= kNumTracks) return true;
    return insertBypass_[static_cast<size_t>(track)].load(std::memory_order_relaxed);
}

void AudioEngine::setTrackSendDelay(int track, double s) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].sendDelay = s;
}

void AudioEngine::setTrackSendReverb(int track, double s) {
    if (track < 0 || track >= kNumTracks) return;
    tracks_[static_cast<size_t>(track)].sendReverb = s;
}

void AudioEngine::setDelayTempo(double bpm) {
    internalDelayBpm_ = std::clamp(bpm, 20.0, 400.0);
    delay_.setTempo(internalDelayBpm_);
    const double norm = std::clamp((internalDelayBpm_ - 40.0) / 200.0, 0.0, 1.0);
    for (int c = 0; c < kNumChannels; ++c) {
        channels_[static_cast<size_t>(c)].setArpInternalBpm(internalDelayBpm_);
        arpMirror_[static_cast<size_t>(c)][7].store(static_cast<float>(norm), std::memory_order_relaxed);
    }
}
void AudioEngine::setDelayDivision(double d) { delay_.setDivision(d); }
void AudioEngine::setDelayFeedback(double f) { delay_.setFeedback(f); }
void AudioEngine::setDelayMix(double m) { delay_.setMix(m); }
void AudioEngine::setDelayDamping(double d) { delay_.setDamping(d); }
void AudioEngine::setDelayPingPong(bool p) { delay_.setPingPong(p); }
void AudioEngine::setDelayType(int type) { delay_.setType(type); }
void AudioEngine::setReverbSize(double s) { reverb_.setSize(s); }
void AudioEngine::setReverbDecay(double d) { reverb_.setDecay(d); }
void AudioEngine::setReverbMix(double m) { reverb_.setMix(m); }
void AudioEngine::setReverbDamping(double d) { reverb_.setDamping(d); }
void AudioEngine::setReverbType(int type) { reverb_.setType(type); }
void AudioEngine::setMasterThreshold(double db) { master_.setThreshold(db); }
void AudioEngine::setMasterRatio(double r) { master_.setRatio(r); }
void AudioEngine::setMasterAttack(double ms) { master_.setAttack(ms); }
void AudioEngine::setMasterRelease(double ms) { master_.setRelease(ms); }
void AudioEngine::setMasterMakeup(double db) { master_.setMakeup(db); }

void AudioEngine::setMasterGain(double db) {
    masterGain_ = std::pow(10.0, db / 20.0);
}

void AudioEngine::setMasterScSource(int s) {
    // 0=MAIN, 1..16=TRK, 17..32=CH (bypass compressor)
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
    std::fill(scBypassL_.begin(), scBypassL_.begin() + frames, 0.0f);
    std::fill(scBypassR_.begin(), scBypassR_.begin() + frames, 0.0f);

    // Merge deferred NoteOffs with this block's events, then defer any NoteOff
    // whose NoteOn is in the SAME block (min gate hold so short notes always fire).
    workEvents_.clear();
    for (const auto& e : pendingNoteOffs_) { if (workEvents_.size() < workEvents_.capacity()) workEvents_.push_back(e); }
    for (int i = 0; i < nMidi; ++i) { if (workEvents_.size() < workEvents_.capacity()) workEvents_.push_back(midi[i]); }
    {
        MidiEvent audEv[64];
        int nAud = static_cast<int>(auditionRing_.pop(audEv, 64));
        for (int i = 0; i < nAud; ++i) { if (workEvents_.size() < workEvents_.capacity()) workEvents_.push_back(audEv[i]); }
    }
    pendingNoteOffs_.clear();
    size_t w = 0;
    for (size_t i = 0; i < workEvents_.size(); ++i) {
        const MidiEvent& e = workEvents_[i];
        if (e.type == MidiEvent::NoteOff) {
            bool hasOn = false;
            for (const auto& o : workEvents_) {
                if (o.type == MidiEvent::NoteOn && o.channel == e.channel && o.a == e.a && o.b > 0) { hasOn = true; break; }
            }
            if (hasOn) { if (pendingNoteOffs_.size() < pendingNoteOffs_.capacity()) pendingNoteOffs_.push_back(e); continue; }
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
    const int scSrc = masterScSource_.load(std::memory_order_relaxed);  // 0=MAIN,1..16=TRK,17..32=CH,33..48=T*,49..64=C*
    const bool stereo = profile_.stereoTracks;
    const int nTracks = profile_.trackInputs;
    bool anySolo = false;
    for (int c = 0; c < profile_.activeChannels; ++c) if (userSolo_[static_cast<size_t>(c)].load(std::memory_order_relaxed)) anySolo = true;
    auto isAudible = [&](int idx) -> bool {
        if (idx < 0 || idx >= kNumChannels) return true;
        if (userMute_[static_cast<size_t>(idx)].load(std::memory_order_relaxed)) return false;
        if (anySolo && !userSolo_[static_cast<size_t>(idx)].load(std::memory_order_relaxed)) return false;
        return true;
    };
    const float kMute = 1.0f - std::expf(-(1.0f / 48000.0f) / 0.003f);
    if (trackInputs != nullptr) {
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
            peak = std::max(peak, std::max(std::fabs(inL[i]), std::fabs(inR[i])));
        }
        trackPeak_[static_cast<size_t>(t)].store(isAudible(t) ? peak : 0.0f, std::memory_order_relaxed);
        fx.eq.process(trackL_.data(), trackR_.data(), frames);
        fx.insert.process(trackL_.data(), trackR_.data(), trackL_.data(), trackR_.data(), frames);
        const bool scBypass = (scSrc >= 1 && scSrc <= kNumTracks && (scSrc - 1) == t);
        const float tTarget = isAudible(t) ? 1.0f : 0.0f;
        for (int i = 0; i < frames; ++i) {
            trackMuteGain_[static_cast<size_t>(t)] += (tTarget - trackMuteGain_[static_cast<size_t>(t)]) * kMute;
            const float mg = trackMuteGain_[static_cast<size_t>(t)];
            const double l = trackL_[static_cast<size_t>(i)] * mg;
            const double r = trackR_[static_cast<size_t>(i)] * mg;
            if (scBypass) {  // T1*..T16*: dry post-FX bypasses the compressor
                scBypassL_[static_cast<size_t>(i)] = static_cast<float>(l);
                scBypassR_[static_cast<size_t>(i)] = static_cast<float>(r);
            } else {
                dryL_[static_cast<size_t>(i)] += static_cast<float>(l);
                dryR_[static_cast<size_t>(i)] += static_cast<float>(r);
            }
            delayInL_[static_cast<size_t>(i)] += static_cast<float>(l * fx.sendDelay);
            delayInR_[static_cast<size_t>(i)] += static_cast<float>(r * fx.sendDelay);
            reverbInL_[static_cast<size_t>(i)] += static_cast<float>(l * fx.sendReverb);
            reverbInR_[static_cast<size_t>(i)] += static_cast<float>(r * fx.sendReverb);
        }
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
    // Panic burst guard clock + Digitakt double-Stop poll (once per block).
    const double renderNowSec = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    {
        const uint32_t dsSeq = g_midiClock.doubleStopSeq.load(std::memory_order_relaxed);
        if (dsSeq != lastDoubleStopSeqSeen_) {
            lastDoubleStopSeqSeen_ = dsSeq;
            globalPanicGuardUntil_ = renderNowSec + 0.150;
        }
    }
    // Mix all external track inputs into a stereo EXT bus for Granular SRC=EXT.
    // Independent of trackMute so even granular-tapped tracks feed the EXT bus.
    std::fill(extMixL_.begin(), extMixL_.begin() + frames, 0.0f);
    std::fill(extMixR_.begin(), extMixR_.begin() + frames, 0.0f);
    if (trackInputs != nullptr) {
        for (int t = 0; t < nTracks; ++t) {
            const float* inL = trackInputs[stereo ? 2 * t : t];
            const float* inR = stereo ? trackInputs[2 * t + 1] : trackInputs[t];
            if (inL == nullptr) inL = silent_.data();
            if (inR == nullptr) inR = inL;
            for (int i = 0; i < frames; ++i) {
                extMixL_[static_cast<size_t>(i)] += inL[i];
                extMixR_[static_cast<size_t>(i)] += inR[i];
            }
        }
        // Gentle normalization so summing many tracks doesn't clip the EXT bus.
        const float norm = nTracks > 0 ? 1.0f / static_cast<float>(nTracks) : 0.0f;
        for (int i = 0; i < frames; ++i) {
            extMixL_[static_cast<size_t>(i)] *= norm;
            extMixR_[static_cast<size_t>(i)] *= norm;
        }
    }

    for (int c = 0; c < nChannels; ++c) {
        Channel& ch = channels_[static_cast<size_t>(c)];
        // Hold a shared_ptr for the whole block so a concurrent setModule() on the
        // message thread cannot free the module mid-render (use-after-free guard).
        auto mod = ch.modulePtr();
        if (!mod) {
            synthPeak_[static_cast<size_t>(c)].store(0.0f, std::memory_order_relaxed);
            continue;
        }
        chanEvents_.clear();
        unsigned int notes = 0;
        bool allNotesOff = false;
        const int rx = midiRx_.load(std::memory_order_relaxed);
        for (int e = 0; e < nEv; ++e) {
            const bool match = (rx == 0) || (workEvents_[e].channel + 1 == rx);
            if (workEvents_[e].channel == c && match) {
                if (chanEvents_.size() < chanEvents_.capacity()) chanEvents_.push_back(workEvents_[e]);
                if (workEvents_[e].type == MidiEvent::CC &&
                    (workEvents_[e].a == 120 || workEvents_[e].a == 121 || workEvents_[e].a == 123)) allNotesOff = true;
                if (workEvents_[e].type == MidiEvent::NoteOn && workEvents_[e].b > 0) {
                    ++notes;
                    chNoteCount_[static_cast<size_t>(c)].fetch_add(1, std::memory_order_relaxed);
                    lastActiveChannel_.store(c, std::memory_order_relaxed);
                    VizNoteEvent vn{};
                    vn.channel = static_cast<uint8_t>(workEvents_[e].channel);
                    vn.note = static_cast<uint8_t>(workEvents_[e].a);
                    vn.velocity = static_cast<uint8_t>(workEvents_[e].b);
                    vn._pad = 0;
                    vizNoteBuf_.pushOne(vn);  // non-blocking; drop if full
                }
            }
        }
        const double nowS0 = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const double bpm0 = (g_midiClock.isActive(nowS0) && g_midiClock.bpm.load(std::memory_order_relaxed) > 1.0)
                               ? g_midiClock.bpm.load(std::memory_order_relaxed) : internalDelayBpm_;
        int seqM = 0;
        MidiEvent seqEvts[64];
        seqM = sequencer_.processTrack(c, bpm0, seqEvts, 64, frames);
        for (int s = 0; s < seqM; ++s) {
            if (chanEvents_.size() < chanEvents_.capacity()) chanEvents_.push_back(seqEvts[s]);
            if (seqEvts[s].type == MidiEvent::NoteOn && seqEvts[s].b > 0) {
                ++notes;
                chNoteCount_[static_cast<size_t>(c)].fetch_add(1, std::memory_order_relaxed);
                lastActiveChannel_.store(c, std::memory_order_relaxed);
                VizNoteEvent vn{};
                vn.channel = static_cast<uint8_t>(c);
                vn.note = static_cast<uint8_t>(seqEvts[s].a);
                vn.velocity = static_cast<uint8_t>(seqEvts[s].b);
                vn._pad = 0;
                vizNoteBuf_.pushOne(vn);
            }
        }
        if (notes > 0) noteOnCount_.fetch_add(notes, std::memory_order_relaxed);
        if (allNotesOff) {
            ch.panicNotes();  // silences arp + module; LFO phase/hold untouched
            panicGuardUntil_[static_cast<size_t>(c)] = renderNowSec + 0.150;
        }
        Module::ProcessContext ctx;
        ctx.tracks = trackInputs;
        ctx.numTracks = kNumTracks;
        ctx.stereo = stereo;
        ctx.extL = extMixL_.data();
        ctx.extR = extMixR_.data();
        ctx.mainL = nullptr;
        ctx.mainR = nullptr;
        // Flow this channel's NoteOn/NoteOff through the Arpeggiator (when the module
        // supports it and ARP != OFF), then render the generated events. This is the
        // live path — Channel::process is NOT used here.
        // Run arpeggiator first so LFO triggers can follow arp NoteOns.
        int arpM = 0;
        if (mod->supportsArp()) {
            arpM = ch.arpProcess(chanEvents_.data(), static_cast<int>(chanEvents_.size()),
                                 arpEvents_.data(), static_cast<int>(arpEvents_.capacity()), frames);
        }
        // Dual LFO non-destructive modulation (base + delta; restore on unmod).
        bool lfoActive = false;
        {
            const double nowS = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
            const double bpm = (g_midiClock.isActive(nowS) && g_midiClock.bpm.load(std::memory_order_relaxed) > 1.0)
                                   ? g_midiClock.bpm.load(std::memory_order_relaxed) : internalDelayBpm_;
            if (!mod->supportsArp() || !ch.arpEnabled()) {
                for (size_t e = 0; e < chanEvents_.size(); ++e)
                    if (chanEvents_[e].type == MidiEvent::NoteOn && chanEvents_[e].b > 0) {
                        ch.lfos(0).trigger();
                        ch.lfos(1).trigger();
                        ch.lfos(2).trigger();
                    }
            } else {
                for (int li = 0; li < 3; ++li) {
                    const int mmode = ch.lfos(li).modeIndex();
                    if (mmode == 2) {  // HOLD: trigger on every arp NoteOn
                        for (int k = 0; k < arpM; ++k)
                            if (arpEvents_[static_cast<size_t>(k)].type == MidiEvent::NoteOn &&
                                arpEvents_[static_cast<size_t>(k)].b > 0) {
                                ch.lfos(li).trigger();
                            }
                    } else if ((mmode == 1 || mmode == 3) && ch.arpCycleTriggered()) {
                        ch.lfos(li).trigger();
                    }
                }
            }
            const int np = mod->numParams();
            const int mSlot = mod->machineChoiceParamIndex();
            int mChoice = 0;
            if (mSlot >= 0 && mSlot < 16) {
                const int nc = mod->params()[static_cast<size_t>(mSlot)].numChoices;
                mChoice = choiceIndex(nc, baseParam_[static_cast<size_t>(c)][static_cast<size_t>(mSlot)]);
            }
            bool discrete[16] = {};
            for (int s = 0; s < 16; ++s) {
                discrete[s] = (s < np) &&
                    (mod->params()[s].hint == WidgetHint::Choice || mod->params()[s].hint == WidgetHint::PdCurve ||
                     (mSlot >= 0 && !mod->isParamSlotActive(s, mChoice)));
            }
            lfoActive =
                (ch.lfos(0).destIndex() != 0 && std::fabs(ch.lfos(0).depthBipolar()) >= 1e-5) ||
                (ch.lfos(1).destIndex() != 0 && std::fabs(ch.lfos(1).depthBipolar()) >= 1e-5) ||
                (ch.lfos(2).destIndex() != 0 && std::fabs(ch.lfos(2).depthBipolar()) >= 1e-5);
            // Advance all LFOs by subFrames and apply the resulting deltas
            // (restore-on-unmod handled per slice via the prev*Mask_ state).
            auto applyLfoSlice = [&](int subFrames) {
                const float off[3] = {ch.lfos(0).advance(subFrames, bpm), ch.lfos(1).advance(subFrames, bpm), ch.lfos(2).advance(subFrames, bpm)};
                float synthDelta[16] = {0};
                float trackDelta[8] = {0};
    for (int i = 0; i < 3; ++i) {
                    const int d = ch.lfos(i).destIndex();
                    if (d >= 1 && d <= 16) synthDelta[d - 1] += off[i] * 0.5f;
                    else if (d >= 17 && d <= 24) trackDelta[d - 17] += off[i] * 0.5f;
                }
                uint16_t mask = 0;
                for (int s = 0; s < 16; ++s) {
                    if (!discrete[s] && std::fabs(synthDelta[s]) > 1e-6f) {
                        const float mv = std::clamp(baseParam_[static_cast<size_t>(c)][static_cast<size_t>(s)] + synthDelta[s], 0.0f, 1.0f);
                        mod->setParam(s, mv);
                        modParamMirror_[static_cast<size_t>(c)][static_cast<size_t>(s)].store(mv, std::memory_order_relaxed);
                        mask |= static_cast<uint16_t>(1u << s);
                    }
                }
                for (int s = 0; s < 16; ++s)
                    if ((prevSynthModMask_[static_cast<size_t>(c)] & (1u << s)) && !(mask & (1u << s))) {
                        mod->setParam(s, baseParam_[static_cast<size_t>(c)][static_cast<size_t>(s)]);
                        modParamMirror_[static_cast<size_t>(c)][static_cast<size_t>(s)].store(baseParam_[static_cast<size_t>(c)][static_cast<size_t>(s)], std::memory_order_relaxed);
                    }
                // when no modulation active, mirror base
                for (int s = 0; s < 16; ++s)
                    if (!(mask & (1u << s)))
                        modParamMirror_[static_cast<size_t>(c)][static_cast<size_t>(s)].store(paramMirror_[static_cast<size_t>(c)][static_cast<size_t>(s)].load(std::memory_order_relaxed), std::memory_order_relaxed);
                prevSynthModMask_[static_cast<size_t>(c)] = mask;
                uint8_t tmask = 0;
                for (int s = 0; s < 8; ++s) {
                    if (std::fabs(trackDelta[s]) <= 1e-6f) continue;
                    const double b = baseTrack_[static_cast<size_t>(c)][static_cast<size_t>(s)] + trackDelta[s];
                    switch (s) {
                        case 0: setTrackGain(c, b * 2.0); break;
                        case 1: setTrackLow(c, b * 48.0 - 24.0); break;
                        case 2: setTrackMid(c, b * 48.0 - 24.0); break;
                        case 3: setTrackHigh(c, b * 48.0 - 24.0); break;
                        case 4: setTrackDrive(c, b); break;
                        case 5: setTrackSendDelay(c, b); break;
                        case 6: setTrackSendReverb(c, b); break;
                        case 7: setTrackPan(c, b * 2.0 - 1.0); break;
                    }
                    tmask |= static_cast<uint8_t>(1u << s);
                }
                for (int s = 0; s < 8; ++s) {
                    if (!((prevTrackModMask_[static_cast<size_t>(c)] & (1u << s)) && !(tmask & (1u << s)))) continue;
                    const double b = baseTrack_[static_cast<size_t>(c)][static_cast<size_t>(s)];
                    switch (s) {
                        case 0: setTrackGain(c, b * 2.0); break;
                        case 1: setTrackLow(c, b * 48.0 - 24.0); break;
                        case 2: setTrackMid(c, b * 48.0 - 24.0); break;
                        case 3: setTrackHigh(c, b * 48.0 - 24.0); break;
                        case 4: setTrackDrive(c, b); break;
                        case 5: setTrackSendDelay(c, b); break;
                        case 6: setTrackSendReverb(c, b); break;
                        case 7: setTrackPan(c, b * 2.0 - 1.0); break;
                    }
                }
                prevTrackModMask_[static_cast<size_t>(c)] = tmask;
            };
            if (!lfoActive) {
                applyLfoSlice(frames);
            } else {
                // LFO-active slicing: arpProcess already ran once for the block
                // (above). Sort arp events once, then render <=64-sample slices
                // additionally split at arp event offsets, stepping the LFOs
                // per slice. Events are delivered in the slice containing
                // their sampleOffset (arp: rebased to 0; chanEvents: rebased
                // slice-local) and ctx.tracks pointers advance by the slice
                // offset so tapped-track inputs stay sample-aligned.
                if (mod->supportsArp() && arpM > 0) {
                    for (int a = 1; a < arpM; ++a) {
                        const MidiEvent key = arpEvents_[static_cast<size_t>(a)];
                        int b = a - 1;
                        while (b >= 0 && arpEvents_[static_cast<size_t>(b)].sampleOffset >
                                          key.sampleOffset) {
                            arpEvents_[static_cast<size_t>(b + 1)] = arpEvents_[static_cast<size_t>(b)];
                            --b;
                        }
                        arpEvents_[static_cast<size_t>(b + 1)] = key;
                    }
                }
                float* adjTracks[32] = {};
                const int ptrCount = std::min(32, stereo ? 2 * profile_.trackInputs : profile_.trackInputs);
                MidiEvent sliceEv[256];
                int pos = 0, idx = 0;
                while (pos < frames) {
                    int segEnd = std::min(pos + 64, frames);
                    if (mod->supportsArp() && idx < arpM) {
                        const int off = arpEvents_[static_cast<size_t>(idx)].sampleOffset;
                        if (off > pos && off < segEnd) segEnd = off;
                    }
                    const int segLen = segEnd - pos;
                    applyLfoSlice(segLen);
                    int cnt = 0;
                    if (mod->supportsArp()) {
                        while (idx < arpM && arpEvents_[static_cast<size_t>(idx)].sampleOffset <= pos) {
                            if (cnt < 256) {
                                sliceEv[cnt] = arpEvents_[static_cast<size_t>(idx)];
                                sliceEv[cnt].sampleOffset = 0;
                                ++cnt;
                            }
                            ++idx;
                        }
                    } else {
                        for (size_t e = 0; e < chanEvents_.size(); ++e) {
                            const int eo = chanEvents_[e].sampleOffset;
                            if (eo >= pos && eo < segEnd && cnt < 256) {
                                sliceEv[cnt] = chanEvents_[e];
                                sliceEv[cnt].sampleOffset = eo - pos;
                                ++cnt;
                            }
                        }
                    }
                    Module::ProcessContext sctx = ctx;
                    if (trackInputs != nullptr) {
                        for (int tp = 0; tp < ptrCount; ++tp)
                            adjTracks[tp] = trackInputs[tp] != nullptr ? trackInputs[tp] + pos : nullptr;
                        sctx.tracks = adjTracks;
                    }
                    sctx.extL = extMixL_.data() + pos;
                    sctx.extR = extMixR_.data() + pos;
                    if (cnt > 0)
                        mod->processCtx(sctx, sliceEv, cnt, chanL_.data() + pos, chanR_.data() + pos, segLen);
                    else
                        mod->processCtx(sctx, nullptr, 0, chanL_.data() + pos, chanR_.data() + pos, segLen);
                    pos = segEnd;
                }
            }
        }
        if (!lfoActive) {
        if (mod->supportsArp()) {
            const int m = arpM;
            if (m <= 0) {
                mod->processCtx(ctx, nullptr, 0, chanL_.data(), chanR_.data(), frames);
            } else {
                // Stable insertion sort by sampleOffset (m is small; no allocation).
                for (int a = 1; a < m; ++a) {
                    const MidiEvent key = arpEvents_[static_cast<size_t>(a)];
                    int b = a - 1;
                    while (b >= 0 && arpEvents_[static_cast<size_t>(b)].sampleOffset >
                                      key.sampleOffset) {
                        arpEvents_[static_cast<size_t>(b + 1)] = arpEvents_[static_cast<size_t>(b)];
                        --b;
                    }
                    arpEvents_[static_cast<size_t>(b + 1)] = key;
                }
                // Slice at each unique sampleOffset; render each segment with
                // slice-local offsets (sample-accurate, zero heap).
                MidiEvent sliceEv[256];
                int pos = 0, idx = 0;
                while (idx < m && pos < frames) {
                    const int off = arpEvents_[static_cast<size_t>(idx)].sampleOffset;
                    if (off > pos) {  // gap before this event's slice: render silence
                        mod->processCtx(ctx, nullptr, 0, chanL_.data() + pos, chanR_.data() + pos,
                                        off - pos);
                        pos = off;
                    }
                    int cnt = 0;
                    while (idx < m && arpEvents_[static_cast<size_t>(idx)].sampleOffset == off) {
                        sliceEv[cnt] = arpEvents_[static_cast<size_t>(idx)];
                        sliceEv[cnt].sampleOffset = 0;
                        ++cnt;
                        ++idx;
                    }
                    int segLen = (idx < m) ? (arpEvents_[static_cast<size_t>(idx)].sampleOffset - pos)
                                           : (frames - pos);
                    if (segLen <= 0) segLen = frames - pos;
                    mod->processCtx(ctx, sliceEv, cnt, chanL_.data() + pos, chanR_.data() + pos,
                                    segLen);
                    pos += segLen;
                }
                if (pos < frames)
                    mod->processCtx(ctx, nullptr, 0, chanL_.data() + pos, chanR_.data() + pos,
                                    frames - pos);
            }
        } else {
            mod->processCtx(ctx, chanEvents_.data(), static_cast<int>(chanEvents_.size()),
                            chanL_.data(), chanR_.data(), frames);
        }
        }  // if (!lfoActive): single-slice dispatch above (sliced path handled it)
        // Sanitize module output (guards against a bad .so plugin).
        for (int i = 0; i < frames; ++i) {
            if (!std::isfinite(chanL_[static_cast<size_t>(i)])) chanL_[static_cast<size_t>(i)] = 0.0f;
            if (!std::isfinite(chanR_[static_cast<size_t>(i)])) chanR_[static_cast<size_t>(i)] = 0.0f;
        }
        float spk = 0.0f;
        for (int i = 0; i < frames; ++i) spk = std::max(spk, std::max(std::fabs(chanL_[static_cast<size_t>(i)]), std::fabs(chanR_[static_cast<size_t>(i)])));
        synthPeak_[static_cast<size_t>(c)].store(spk, std::memory_order_relaxed);
        // Route synth output through this channel's synth-side TrackFx chain
        // (gain/pan + synthEq + synthInsert; never shares state with the
        // external Digitakt track path above).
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
        cfx.synthEq.process(chanL_.data(), chanR_.data(), frames);
        cfx.synthInsert.process(chanL_.data(), chanR_.data(), chanL_.data(), chanR_.data(), frames);
        // Capture this channel's output if it is the selected sidechain source (CH1..16).
        if (scSrc >= 17 && scSrc - 17 == c) {
            for (int i = 0; i < frames; ++i)
                scBuf_[static_cast<size_t>(i)] = static_cast<float>(0.5 * (chanL_[static_cast<size_t>(i)] + chanR_[static_cast<size_t>(i)]));
        }
        const double sd = ch.sendDelay() + cfx.sendDelay;
        const double sr = ch.sendReverb() + cfx.sendReverb;
        const bool scBypass = (scSrc >= 17 && scSrc <= 32 && (scSrc - 17) == c);
        const float cTarget = isAudible(c) ? 1.0f : 0.0f;
        for (int i = 0; i < frames; ++i) {
            chanMuteGain_[static_cast<size_t>(c)] += (cTarget - chanMuteGain_[static_cast<size_t>(c)]) * kMute;
            const float mg = chanMuteGain_[static_cast<size_t>(c)];
            const double l = chanL_[static_cast<size_t>(i)] * mg;
            const double r = chanR_[static_cast<size_t>(i)] * mg;
            if (scBypass) {  // C1*..C16*: dry post-FX bypasses the compressor
                scBypassL_[static_cast<size_t>(i)] = static_cast<float>(l);
                scBypassR_[static_cast<size_t>(i)] = static_cast<float>(r);
                scBuf_[static_cast<size_t>(i)] = static_cast<float>(0.5 * (l + r));
            } else {
                dryL_[static_cast<size_t>(i)] += static_cast<float>(l);
                dryR_[static_cast<size_t>(i)] += static_cast<float>(r);
            }
            delayInL_[static_cast<size_t>(i)] += static_cast<float>(l * sd);
            delayInR_[static_cast<size_t>(i)] += static_cast<float>(r * sd);
            reverbInL_[static_cast<size_t>(i)] += static_cast<float>(l * sr);
            reverbInR_[static_cast<size_t>(i)] += static_cast<float>(r * sr);
        }
        // scale synth peak for meters
        float pk = synthPeak_[static_cast<size_t>(c)].load(std::memory_order_relaxed);
        synthPeak_[static_cast<size_t>(c)].store(isAudible(c) ? pk : 0.0f, std::memory_order_relaxed);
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

    for (int e = 0; e < nEv; ++e) {
        if (workEvents_[e].type == MidiEvent::ProgramChange) {
            const int rx = midiRx_.load(std::memory_order_relaxed);
            if (rx == 0 || workEvents_[e].channel + 1 == rx) {
                lastProgramChange_.store(workEvents_[e].a, std::memory_order_relaxed);
                lastProgramChannel_.store(workEvents_[e].channel, std::memory_order_relaxed);
                programChangeSeq_.fetch_add(1, std::memory_order_release);
            }
        }
    }

    // Sync delay tempo to live MIDI clock when active; restore the session's
    // internal tempo on the active->inactive edge (cable unplug / timeout).
    {
        const double nowS2 = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (g_midiClock.isActive(nowS2)) {
            const double ebpm = g_midiClock.bpm.load(std::memory_order_relaxed);
            if (ebpm > 1.0) delay_.setTempo(ebpm);
            delayClockWasActive_ = true;
        } else if (delayClockWasActive_) {
            delay_.setTempo(internalDelayBpm_);
            delayClockWasActive_ = false;
        }
    }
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
    } else if (scSrc >= 1 && scSrc <= 2 * kNumTracks) {
        for (int i = 0; i < frames; ++i)
            scBuf_[static_cast<size_t>(i)] =
                static_cast<float>(0.5 * (scBypassL_[static_cast<size_t>(i)] + scBypassR_[static_cast<size_t>(i)]));
    }

    // Master compressor + gain
    master_.processSidechain(dryL_.data(), dryR_.data(), scBuf_.data(), frames);
    // SCS bypass (TRK/CH 1..32): sum the excluded post-FX signal back in clean.
    if (scSrc >= 1 && scSrc <= 2 * kNumTracks) {
        for (int i = 0; i < frames; ++i) {
            dryL_[static_cast<size_t>(i)] = static_cast<float>(dryL_[static_cast<size_t>(i)] + scBypassL_[static_cast<size_t>(i)]);
            dryR_[static_cast<size_t>(i)] = static_cast<float>(dryR_[static_cast<size_t>(i)] + scBypassR_[static_cast<size_t>(i)]);
        }
    }
    const double mg = masterGain_;
    float masterPk = 0.0f;

    // Capture the exact final stereo samples for the visualizer (always) and
    // the recording buffer (when active).  Batch through a fixed stack buffer
    // so the SPSC indices update at most once per 64 frames -- zero heap use.
    const bool recActive = recActive_.load(std::memory_order_acquire);
    const bool localNull = (outLocalL == nullptr || outLocalR == nullptr);
    const bool usbNull = (outUsbL == nullptr || outUsbR == nullptr);
    StereoFrame batch[64];
    int batchN = 0;
    auto flushBatch = [&]() {
        if (batchN <= 0) return;
        const size_t count = static_cast<size_t>(batchN);
        vizAudioBuf_.push(batch, count);  // non-blocking; drop if full
        if (recActive) {
            const size_t pushed = recBuf_.push(batch, count);
            recFrames_.fetch_add(pushed, std::memory_order_relaxed);
            recDroppedFrames_.fetch_add(count - pushed, std::memory_order_relaxed);
        }
        batchN = 0;
    };

    for (int i = 0; i < frames; ++i) {
        double l = dryL_[static_cast<size_t>(i)] * mg;
        double r = dryR_[static_cast<size_t>(i)] * mg;
        // Global NaN/Inf guard + soft safety ceiling so one bad module can't poison the bus.
        if (!std::isfinite(l)) { l = 0.0; master_.reset(); }
        if (!std::isfinite(r)) { r = 0.0; master_.reset(); }
        l = std::tanh(l);
        r = std::tanh(r);
        masterPk = std::max(masterPk, static_cast<float>(std::max(std::fabs(l), std::fabs(r))));
        const StereoFrame f{static_cast<float>(l), static_cast<float>(r)};
        if (!localNull) {
            outLocalL[i] = f.l;
            outLocalR[i] = f.r;
        }
        if (!usbNull) {
            if (usbSend_) {
                outUsbL[i] = f.l;
                outUsbR[i] = f.r;
            } else {
                outUsbL[i] = 0.0f;
                outUsbR[i] = 0.0f;
            }
        }
        batch[batchN++] = f;
        if (batchN == 64) flushBatch();
    }
    flushBatch();

    masterPeak_.store(masterPk, std::memory_order_relaxed);
    compGR_.store(master_.gainReduction(), std::memory_order_relaxed);
}

void AudioEngine::auditionNote(int channel, int note, int velocity, bool on) {
    MidiEvent ev{};
    ev.type = on ? MidiEvent::NoteOn : MidiEvent::NoteOff;
    ev.channel = std::clamp(channel, 0, kNumChannels - 1);
    ev.a = std::clamp(note, 0, 127);
    ev.b = on ? std::clamp(velocity, 0, 127) : 0;
    ev.sampleOffset = 0;
    ev.value = 0.0;
    auditionRing_.push(&ev, 1);
}

void AudioEngine::setRecordingActive(bool active) {
    recActive_.store(active, std::memory_order_release);
    if (active) {
        recFrames_.store(0, std::memory_order_relaxed);
        recDroppedFrames_.store(0, std::memory_order_relaxed);
    }
}

bool AudioEngine::isRecordingActive() const {
    return recActive_.load(std::memory_order_acquire);
}

void AudioEngine::clearRecordingBuffer() { recBuf_.clear(); }

size_t AudioEngine::popRecordedFrames(StereoFrame* dst, size_t maxFrames) {
    return recBuf_.pop(dst, maxFrames);
}

uint64_t AudioEngine::recordedFrames() const {
    return recFrames_.load(std::memory_order_relaxed);
}

uint64_t AudioEngine::droppedRecordFrames() const {
    return recDroppedFrames_.load(std::memory_order_relaxed);
}

size_t AudioEngine::popVizAudio(StereoFrame* dst, size_t maxFrames) {
    return vizAudioBuf_.pop(dst, maxFrames);
}

size_t AudioEngine::popVizNotes(VizNoteEvent* dst, size_t maxEvents) {
    return vizNoteBuf_.pop(dst, maxEvents);
}

float AudioEngine::trackPeak(int track) const {
    if (track < 0 || track >= kNumTracks) return 0.0f;
    return trackPeak_[static_cast<size_t>(track)].load(std::memory_order_relaxed);
}

float AudioEngine::channelPeak(int track) const {
    if (track < 0 || track >= kNumTracks) return 0.0f;
    float tp = trackPeak_[static_cast<size_t>(track)].load(std::memory_order_relaxed);
    float sp = synthPeak_[static_cast<size_t>(track)].load(std::memory_order_relaxed);
    return std::max(tp, sp);
}

float AudioEngine::masterPeak() const { return masterPeak_.load(std::memory_order_relaxed); }
float AudioEngine::compGainReduction() const { return compGR_.load(std::memory_order_relaxed); }
unsigned int AudioEngine::noteOnCount() const { return noteOnCount_.load(std::memory_order_relaxed); }
uint32_t AudioEngine::channelNoteCount(int channel) const {
    if (channel < 0 || channel >= kNumChannels) return 0;
    return chNoteCount_[static_cast<size_t>(channel)].load(std::memory_order_relaxed);
}
unsigned int AudioEngine::ccCount() const { return ccCount_.load(std::memory_order_relaxed); }

float AudioEngine::modulatedParamMirror(int channel, int index) const {
    if (channel < 0 || channel >= kNumChannels || index < 0 || index >= 16) return -1.0f;
    return modParamMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)].load(std::memory_order_relaxed);
}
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
    const int t = focusTrack_.load(std::memory_order_relaxed);
    if (t < 0 || t >= kNumTracks) return -1.0f;
    return trackMirror_[static_cast<size_t>(t)][static_cast<size_t>(index)].load(std::memory_order_relaxed);
}

float AudioEngine::arpMirror(int channel, int index) const {
    if (channel < 0 || channel >= kNumChannels || index < 0 || index >= 8) return -1.0f;
    return arpMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)]
        .load(std::memory_order_relaxed);
}

void AudioEngine::setArpMirror(int channel, int index, float v) {
    if (channel < 0 || channel >= kNumChannels || index < 0 || index >= 8) return;
    arpMirror_[static_cast<size_t>(channel)][static_cast<size_t>(index)]
        .store(v, std::memory_order_relaxed);
}

void AudioEngine::setChannelConfigParam(int ch, int index, double norm) {
    if (ch < 0 || ch >= kNumChannels || index < 0 || index >= 8) return;
    auto mod = module(ch);
    if (mod) mod->setConfigParam(index, norm);
    configMirror_[static_cast<size_t>(ch)][static_cast<size_t>(index)].store(static_cast<float>(norm), std::memory_order_relaxed);
}

float AudioEngine::configMirror(int ch, int index) const {
    if (ch < 0 || ch >= kNumChannels || index < 0 || index >= 8) return -1.0f;
    return configMirror_[static_cast<size_t>(ch)][static_cast<size_t>(index)].load(std::memory_order_relaxed);
}

void AudioEngine::setConfigMirror(int ch, int index, float v) {
    if (ch < 0 || ch >= kNumChannels || index < 0 || index >= 8) return;
    configMirror_[static_cast<size_t>(ch)][static_cast<size_t>(index)].store(v, std::memory_order_relaxed);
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
        case 4: setTrackDrive(t, n);
                // Sync STRIP INS <-> INSERT MIX: both control the wet amount.
                insertMirror_[static_cast<size_t>(t)][7].store(static_cast<float>(n), std::memory_order_relaxed);
                break;
        case 5: setTrackSendDelay(t, n); break;
        case 6: setTrackSendReverb(t, n); break;
        case 7: setTrackPan(t, n * 2.0 - 1.0); break;
    }
    trackMirror_[static_cast<size_t>(t)][static_cast<size_t>(slot)].store(static_cast<float>(n), std::memory_order_relaxed);
    if (slot >= 0 && slot < 8) baseTrack_[static_cast<size_t>(t)][static_cast<size_t>(slot)] = static_cast<float>(n);
}

void AudioEngine::applyMasterParam(int slot, double n) {
    if (slot < 0 || slot >= 16) return;
    switch (slot) {
        case 0: setDelayDivision(kDelayDivisions[choiceIndex(12, n)].beats); break;
        case 1: setDelayFeedback(n * 0.95); break;
        case 2: setDelayMix(n); break;
        case 3: setReverbSize(n); break;
        case 4: setReverbMix(n); break;
        // Page A slots 5..7: delay/reverb tone controls (deduped from the old
        // THR/RATIO/GAIN duplicates; the compressor lives on Page B 13..15).
        case 5: setDelayDamping(n); break;
        case 6: setReverbDecay(n); break;
        case 7: setReverbDamping(n); break;
        // Page B: sidechain + remaining comp controls.
        case 8: setMasterScSource(static_cast<int>(std::round(n * 32.0))); break;  // 0..32
        case 9: setMasterAttack(0.5 * std::pow(200.0, n)); break;                  // 0.5..100ms (exp)
        case 10: setMasterRelease(15.0 * std::pow(80.0, n)); break;               // 15..1200ms (exp)
        case 11: setMasterScHpf(n * 2000.0); break;                               // 0..2000Hz
        case 12: setMasterCompMix(n); break;
        case 13: setMasterThreshold(-40.0 + n * 40.0); break;                     // -40..0 dB
        case 14: setMasterRatio(1.0 + n * 19.0); break;
        case 15: setMasterGain(n * 48.0 - 24.0); break;
    }
    masterMirror_[static_cast<size_t>(slot)].store(static_cast<float>(n), std::memory_order_relaxed);
}

void AudioEngine::dispatchCc(const MidiEvent& ev) {
    // Channel Mode / panic CCs (All Sound Off 120, Reset All 121, All Notes Off 123, etc.)
    // never touch parameter slots, the custom CC map, or lastCcNumber_ (MIDI
    // Learn) — this check must stay BEFORE the lastCcNumber_ store below.
    if (ev.a >= 120) {
        if (verbose_) std::fprintf(stderr, "[cc] DROP channel-mode cc=%d tab=%d focus=%d\n", ev.a, activeTab_.load(std::memory_order_relaxed), ccFocus_.load(std::memory_order_relaxed));
        return;
    }
    // Panic burst guard: suppress param CCs for 150 ms after a panic CC on
    // this channel (Digitakt double-stop burst), and globally for 150 ms
    // after two 0xFC Stops within 500 ms. Applies regardless of CC focus/tab
    // so SCREEN-mode bursts cannot overwrite SYNTH/LFO/MASTER params.
    {
        const double nowSec = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (nowSec < globalPanicGuardUntil_) return;
        const int gc = ev.channel;
        if (gc >= 0 && gc < kNumChannels && nowSec < panicGuardUntil_[static_cast<size_t>(gc)]) return;
    }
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
        // Strict bank: no silent auto-flip (prevents stray CCs from switching banks).
        if (slot < 0 || slot >= 16) {
            if (verbose_) std::fprintf(stderr, "[cc] DROP bank/slot OOR cc=%d bank=%d slot=%d tab=%d focus=%d ch=%d\n", ev.a, bank, slot, tab, focus, ev.channel);
            return;
        }
    }
    const double n = static_cast<double>(ev.b) / 127.0;

    // CC soft-takeover (pickup): in direct mode always apply; in pickup mode
    // require the incoming value to be near the current value (or to have
    // crossed it since the last CC) before latching.
    const int ccCh = (c >= 0 && c < kNumChannels) ? c : 0;
    auto pickup = [&](bool& latched, float cur, float& prev, bool& hasPrev) -> bool {
        if (!ccPickup_.load(std::memory_order_relaxed)) { latched = true; return true; }
        if (latched) return true;
        const bool ok = std::abs(n - cur) <= 0.04f ||
                        (hasPrev && ((prev - cur) * (n - cur) <= 0.0f));
        prev = static_cast<float>(n);
                    hasPrev = true;
        if (!ok) {
            pickupBlockedSeq_.fetch_add(1, std::memory_order_relaxed);
            if (verbose_) std::fprintf(stderr, "[cc] DROP pickup blocked: pkp=%d cur=%.3f n=%.3f prev=%.3f tab=%d focus=%d bank=%d ch=%d cc=%d slot=%d\n",
                                       ccPickup_.load(std::memory_order_relaxed), cur, n, prev, tab, focus, bank, ev.channel, ev.a, slot);
            return false;
        }
        latched = true;
        return true;
    };

    // ARP tab (activeTab 1): CC 70-77 (slot 0..7) drive the arpeggiator.
    // SCREEN focus only: with SYNTH focus (focus == 0) every CC routes to the
    // SYNTH branch below, even while the ARP/LFO tabs are on screen.
    if (tab == 1 && focus != 0) {
        const int c = ev.channel;
        if (c < 0 || c >= profile_.activeChannels) return;
        Module* m = channels_[static_cast<size_t>(c)].module();
        if (m == nullptr || !m->supportsArp() || slot >= 8) {
            if (verbose_) std::fprintf(stderr, "[cc] DROP ARP m=%p arp=%d slot=%d tab=%d focus=%d bank=%d ch=%d cc=%d\n",
                                       static_cast<void*>(m), m ? m->supportsArp() : 0, slot, tab, focus, bank, ev.channel, ev.a);
            return;
        }
        float cur = arpMirror(c, slot);
        if (cur < 0.0f) cur = 0.5f;
        if (!pickup(arpLatched_[static_cast<size_t>(c)][static_cast<size_t>(slot)], cur,
                    lastCcSeen_[static_cast<size_t>(ccCh)][static_cast<size_t>(ev.a)],
                    hasLastCc_[static_cast<size_t>(ccCh)][static_cast<size_t>(ev.a)])) return;
        channels_[static_cast<size_t>(c)].setArpParam(slot, n);
        // ONLY the dedicated ARP mirror -- never paramMirror_, and never the
        // SYNTH auto-page-flip sequence (suppressed on ARP/TRK FX/MASTER).
        arpMirror_[static_cast<size_t>(c)][static_cast<size_t>(slot)]
            .store(static_cast<float>(n), std::memory_order_relaxed);
        lastActiveChannel_.store(c, std::memory_order_relaxed);
        // CC-activity telemetry for the editor flash (only reached when the
        // CC applied: pickup-blocked/OOR CCs returned above, seq untouched).
        arpCcChannel_.store(c, std::memory_order_relaxed);
        arpCcSlot_.store(slot, std::memory_order_relaxed);
        arpCcSeq_.fetch_add(1, std::memory_order_relaxed);
        if (verbose_) std::fprintf(stderr, "[cc] ARP ch=%d cc=%d slot=%d val=%.3f\n", c + 1, ev.a, slot, n);
        return;
    }

    if (tab == 4 && focus != 0) {
        // LFO tab (SCREEN focus only): CC 70-85 -> LFO 1/2 param 0..7, behind
        // the same soft-takeover pickup as every other tab so a stray knob
        // CC can never jump an LFO param or flip the editor page.
        // When activeLfoPage_ == 2, slots 0..7 route to LFO 3 (mirror slots 16..23).
        if (c < 0 || c >= kNumChannels) return;
        int mirrorSlot = slot;
        int lfoIdx = slot / 8;
        int lfoParam = slot % 8;
        if (activeLfoPage_ == 2 && slot < 8) {
            lfoIdx = 2;
            lfoParam = slot;
            mirrorSlot = 16 + slot;
        }
        float cur = lfoMirror(c, mirrorSlot);
        if (cur < 0.0f) cur = 0.5f;
        if (!pickup(lfoLatched_[static_cast<size_t>(c)][static_cast<size_t>(mirrorSlot)], cur,
                    lastCcSeen_[static_cast<size_t>(ccCh)][static_cast<size_t>(ev.a)],
                    hasLastCc_[static_cast<size_t>(ccCh)][static_cast<size_t>(ev.a)])) return;
        channels_[static_cast<size_t>(c)].lfos(lfoIdx).setParam(lfoParam, n);
        lfoMirror_[static_cast<size_t>(c)][static_cast<size_t>(mirrorSlot)].store(static_cast<float>(n), std::memory_order_relaxed);
        lfoCcSlot_.store(mirrorSlot, std::memory_order_relaxed);
        lfoCcChannel_.store(c, std::memory_order_relaxed);
        lfoCcSeq_.fetch_add(1, std::memory_order_relaxed);
        if (verbose_) std::fprintf(stderr, "[cc] LFO ch=%d cc=%d slot=%d val=%.3f\n", c + 1, ev.a, mirrorSlot, n);
        return;
    }

    if (focus == 0 || tab == 0) {
        // SYNTH: route to the event's channel module (Page A = slot 0..7, Page B = 8..15).
        if (c < 0 || c >= profile_.activeChannels) return;
        Module* m = channels_[static_cast<size_t>(c)].module();
        if (m == nullptr) {
            if (verbose_) std::fprintf(stderr, "[cc] DROP SYNTH mod=null ch=%d cc=%d slot=%d tab=%d focus=%d bank=%d\n", c, ev.a, slot, tab, focus, bank);
            return;
        }
        if (slot >= m->numParams()) {
            if (verbose_) std::fprintf(stderr, "[cc] DROP SYNTH slot>=numParams slot=%d np=%d ch=%d cc=%d tab=%d focus=%d bank=%d\n", slot, m->numParams(), c, ev.a, tab, focus, bank);
            return;
        }
        float cur = paramMirror(c, slot);
        if (cur < 0.0f) cur = 0.5f;
        if (!pickup(paramLatched_[static_cast<size_t>(c)][static_cast<size_t>(slot)], cur,
                    lastCcSeen_[static_cast<size_t>(ccCh)][static_cast<size_t>(ev.a)],
                    hasLastCc_[static_cast<size_t>(ccCh)][static_cast<size_t>(ev.a)])) return;
        if (isSlotLfoLocked(c, false, slot)) {
            lfoLockBlockedSeq_.fetch_add(1, std::memory_order_relaxed);
            if (verbose_) std::fprintf(stderr, "[cc] DROP lfo-locked SYNTH ch=%d slot=%d cc=%d\n", c, slot, ev.a);
            return;
        }
        m->setParam(slot, n);
        baseParam_[static_cast<size_t>(c)][static_cast<size_t>(slot)] = static_cast<float>(n);
        paramMirror_[static_cast<size_t>(c)][static_cast<size_t>(slot)]
            .store(static_cast<float>(n), std::memory_order_relaxed);
        lastActiveChannel_.store(c, std::memory_order_relaxed);
        synthCcChannel_.store(c, std::memory_order_relaxed);
        synthCcSlot_.store(slot, std::memory_order_relaxed);
        synthCcSeq_.fetch_add(1, std::memory_order_relaxed);
        if (verbose_) std::fprintf(stderr, "[cc] SYNTH ch=%d cc=%d bank=%d slot=%d val=%.3f\n", c + 1, ev.a, bank, slot, n);
    } else if (tab == 2) {
        if (slot >= 8) {
            if (verbose_) std::fprintf(stderr, "[cc] DROP TRKFX slot>=8 slot=%d tab=%d focus=%d bank=%d ch=%d cc=%d\n", slot, tab, focus, bank, ev.channel, ev.a);
            return;
        }
        const int t = focusTrack_.load(std::memory_order_relaxed);
        float cur = fxMirror(slot);
        if (cur < 0.0f) cur = 0.5f;
        if (!pickup(trackLatched_[static_cast<size_t>(t)][static_cast<size_t>(slot)], cur,
                    lastCcSeen_[0][static_cast<size_t>(ev.a)], hasLastCc_[0][static_cast<size_t>(ev.a)])) return;
        if (isSlotLfoLocked(t, true, slot)) {
            lfoLockBlockedSeq_.fetch_add(1, std::memory_order_relaxed);
            if (verbose_) std::fprintf(stderr, "[cc] DROP lfo-locked TRKFX t=%d slot=%d cc=%d\n", t, slot, ev.a);
            return;
        }
        applyTrackParam(slot, n);  // TRK FX: slot 0..7 (sets baseTrack_)
        // CC-activity telemetry for the editor flash. This branch targets
        // focusTrack_ (t above), NOT ev.channel: applyTrackParam() also acts
        // on focusTrack_. Only reached when the CC applied (pickup-blocked,
        // LFO-locked and slot>=8 CCs returned above, seq untouched).
        trackCcTrack_.store(t, std::memory_order_relaxed);
        trackCcSlot_.store(slot, std::memory_order_relaxed);
        trackCcSeq_.fetch_add(1, std::memory_order_relaxed);
        if (verbose_) std::fprintf(stderr, "[cc] TRKFX cc=%d bank=%d slot=%d val=%.3f\n", ev.a, bank, slot, n);
    } else if (tab == 5 && focus != 0) {
        // FX -> INSERT tab (SCREEN focus only): CC 0-7 -> insert param slot 0..7
        // on focusTrack_, with soft-takeover pickup.
        if (slot >= 8) {
            if (verbose_) std::fprintf(stderr, "[cc] DROP INSERT slot>=8 slot=%d tab=%d focus=%d bank=%d ch=%d cc=%d\n", slot, tab, focus, bank, ev.channel, ev.a);
            return;
        }
        const int t = focusTrack_.load(std::memory_order_relaxed);
        float cur = insertMirror(t, slot);
        if (cur < 0.0f) cur = 0.5f;
        if (!pickup(insertLatched_[static_cast<size_t>(t)][static_cast<size_t>(slot)], cur,
                    lastCcSeen_[0][static_cast<size_t>(ev.a)], hasLastCc_[0][static_cast<size_t>(ev.a)])) return;
        setTrackInsertParam(t, slot, n);
        insertCcTrack_.store(t, std::memory_order_relaxed);
        insertCcSlot_.store(slot, std::memory_order_relaxed);
        insertCcSeq_.fetch_add(1, std::memory_order_relaxed);
        if (verbose_) std::fprintf(stderr, "[cc] INSERT cc=%d bank=%d slot=%d val=%.3f\n", ev.a, bank, slot, n);
    } else {
        float cur = masterMirror(slot);
        if (cur < 0.0f) cur = 0.5f;
        if (!pickup(masterLatched_[static_cast<size_t>(slot)], cur,
                    lastCcSeen_[0][static_cast<size_t>(ev.a)], hasLastCc_[0][static_cast<size_t>(ev.a)])) return;
        applyMasterParam(slot, n);  // MASTER: slot 0..15
        masterCcSlot_.store(slot, std::memory_order_relaxed);
        masterCcSeq_.fetch_add(1, std::memory_order_relaxed);
        if (verbose_) std::fprintf(stderr, "[cc] MASTER cc=%d bank=%d slot=%d val=%.3f\n", ev.a, bank, slot, n);
    }
}

void AudioEngine::setSequencerPlaying(bool p) { sequencer_.setPlaying(p); }
bool AudioEngine::isSequencerPlaying() const { return sequencer_.isPlaying(); }
void AudioEngine::setTrackPattern(int track, const TrackPattern& pat) { sequencer_.setPattern(track, pat); }
const TrackPattern& AudioEngine::trackPattern(int track) const { return sequencer_.pattern(track); }
TrackPattern& AudioEngine::trackPattern(int track) { return sequencer_.pattern(track); }
int AudioEngine::sequencerCurrentStep(int track) const { return sequencer_.currentStep(track); }
void AudioEngine::resetSequencer() { sequencer_.reset(); }
void AudioEngine::requestSequencerFlush(int track) { sequencer_.requestFlushTrack(track); }
void AudioEngine::setTrackUserMute(int track, bool m) { if (track>=0 && track<kNumChannels) userMute_[static_cast<size_t>(track)].store(m, std::memory_order_relaxed); }
bool AudioEngine::trackUserMute(int track) const { if (track<0 || track>=kNumChannels) return false; return userMute_[static_cast<size_t>(track)].load(std::memory_order_relaxed); }
void AudioEngine::setTrackUserSolo(int track, bool s) { if (track>=0 && track<kNumChannels) userSolo_[static_cast<size_t>(track)].store(s, std::memory_order_relaxed); }
bool AudioEngine::trackUserSolo(int track) const { if (track<0 || track>=kNumChannels) return false; return userSolo_[static_cast<size_t>(track)].load(std::memory_order_relaxed); }

void AudioEngine::reset() {
    for (int i = 0; i < kNumChannels; ++i) {
        channels_[static_cast<size_t>(i)].reset();
    }
    for (int i = 0; i < kNumTracks; ++i) {
        tracks_[static_cast<size_t>(i)].eq.reset();
        tracks_[static_cast<size_t>(i)].insert.reset();
        tracks_[static_cast<size_t>(i)].synthEq.reset();
        tracks_[static_cast<size_t>(i)].synthInsert.reset();
    }
    delay_.reset();
    reverb_.reset();
    master_.reset();
    sequencer_.reset();
    for (int i = 0; i < kNumChannels; ++i) { userMute_[static_cast<size_t>(i)].store(false, std::memory_order_relaxed); userSolo_[static_cast<size_t>(i)].store(false, std::memory_order_relaxed); trackMuteGain_[static_cast<size_t>(i)] = 1.0f; chanMuteGain_[static_cast<size_t>(i)] = 1.0f; }
}

void AudioEngine::resetPickupAll() {
    for (auto& r : paramLatched_) r.fill(false);
    for (auto& r : lfoLatched_) r.fill(false);
    for (auto& r : arpLatched_) r.fill(false);
    for (auto& r : trackLatched_) r.fill(false);
    for (auto& r : insertLatched_) r.fill(false);
    masterLatched_.fill(false);
    for (auto& r : hasLastCc_) r.fill(false);
    for (auto& r : lastCcSeen_) r.fill(0.0f);
}

bool AudioEngine::isSlotLfoLocked(int ch, bool isTrackFx, int slot) const {
    if (!lfoCcLock_.load(std::memory_order_relaxed)) return false;
    if (ch < 0 || ch >= kNumChannels) return false;
    const int want = isTrackFx ? (17 + slot) : (1 + slot);
    for (int i = 0; i < 2; ++i) {
        const ModLfo& l = channels_[static_cast<size_t>(ch)].lfos(i);
        if (std::fabs(l.depthBipolar()) > 1e-4 && l.destIndex() == want) return true;
    }
    return false;
}

void AudioEngine::setChannelLfoParam(int ch, int slot, double norm) {
    if (ch < 0 || ch >= kNumChannels || slot < 0 || slot >= 24) return;
    norm = std::clamp(norm, 0.0, 1.0);
    channels_[static_cast<size_t>(ch)].lfos(static_cast<int>(slot) / 8).setParam(slot % 8, norm);
    lfoMirror_[static_cast<size_t>(ch)][static_cast<size_t>(slot)].store(static_cast<float>(norm), std::memory_order_relaxed);
    lfoLatched_[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = false;
    paramLatched_[static_cast<size_t>(ch)][static_cast<size_t>(slot % 8)] = false;
    const int t = focusTrack_.load(std::memory_order_relaxed);
    if (t >= 0 && t < kNumTracks) trackLatched_[static_cast<size_t>(t)][static_cast<size_t>(slot % 8)] = false;
}

float AudioEngine::lfoMirror(int ch, int slot) const {
    if (ch < 0 || ch >= kNumChannels || slot < 0 || slot >= 24) return -1.0f;
    return lfoMirror_[static_cast<size_t>(ch)][static_cast<size_t>(slot)].load(std::memory_order_relaxed);
}

void AudioEngine::setLfoMirror(int ch, int slot, float v) {
    if (ch < 0 || ch >= kNumChannels || slot < 0 || slot >= 24) return;
    lfoMirror_[static_cast<size_t>(ch)][static_cast<size_t>(slot)].store(v, std::memory_order_relaxed);
}

int AudioEngine::lfoTargetDest(int ch, int lfoIdx) const {
    if (ch < 0 || ch >= kNumChannels || lfoIdx < 0 || lfoIdx > 2) return 0;
    return channels_[static_cast<size_t>(ch)].lfos(lfoIdx).destIndex();
}

float AudioEngine::lfoDepth(int ch, int lfoIdx) const {
    if (ch < 0 || ch >= kNumChannels || lfoIdx < 0 || lfoIdx > 2) return 0.0f;
    return static_cast<float>(channels_[static_cast<size_t>(ch)].lfos(lfoIdx).depthBipolar());
}

void AudioEngine::syncToSession(Session& s) const {
    for (int c = 0; c < kNumChannels; ++c) {
        for (int i = 0; i < 16; ++i) {
            const float v = paramMirror(c, i);
            if (v >= 0.0f) s.channelParam[static_cast<size_t>(c)][static_cast<size_t>(i)] = v;
        }
        for (int i = 0; i < 8; ++i) {
            const float v = arpMirror(c, i);
            if (v >= 0.0f) s.channelArp[static_cast<size_t>(c)][static_cast<size_t>(i)] = v;
        }
        for (int i = 0; i < 24; ++i) {
            const float v = lfoMirror(c, i);
            if (v >= 0.0f) s.channelLfo[static_cast<size_t>(c)][static_cast<size_t>(i)] = v;
        }
        for (int i = 0; i < 8; ++i) {
            const float v = configMirror(c, i);
            if (v >= 0.0f) s.channelConfigParam[static_cast<size_t>(c)][static_cast<size_t>(i)] = v;
        }
    }
    s.lfoCcLock = lfoCcLock_.load(std::memory_order_relaxed);
    for (int c = 0; c < kNumChannels; ++c) {
        s.trackUserMute[static_cast<size_t>(c)] = userMute_[static_cast<size_t>(c)].load(std::memory_order_relaxed);
        s.trackUserSolo[static_cast<size_t>(c)] = userSolo_[static_cast<size_t>(c)].load(std::memory_order_relaxed);
    }
    for (int t = 0; t < kNumTracks; ++t) {
        auto g = [&](int slot) { return trackMirror_[static_cast<size_t>(t)][static_cast<size_t>(slot)].load(std::memory_order_relaxed); };
        float n;
        n = g(0); if (n >= 0.0f) s.trackGain[static_cast<size_t>(t)] = n * 2.0;
        n = g(1); if (n >= 0.0f) s.trackLow[static_cast<size_t>(t)] = n * 48.0 - 24.0;
        n = g(2); if (n >= 0.0f) s.trackMid[static_cast<size_t>(t)] = n * 48.0 - 24.0;
        n = g(3); if (n >= 0.0f) s.trackHigh[static_cast<size_t>(t)] = n * 48.0 - 24.0;
        n = g(4); if (n >= 0.0f) s.trackDrive[static_cast<size_t>(t)] = n;
        n = g(5); if (n >= 0.0f) s.trackSendDelay[static_cast<size_t>(t)] = n;
        n = g(6); if (n >= 0.0f) s.trackSendReverb[static_cast<size_t>(t)] = n;
        n = g(7); if (n >= 0.0f) s.trackPan[static_cast<size_t>(t)] = n * 2.0 - 1.0;
        s.trackFxType[static_cast<size_t>(t)] = trackFxType(t);
        s.trackInsertType[static_cast<size_t>(t)] = trackInsertType(t);
        for (int s2 = 0; s2 < 8; ++s2) {
            const float v = insertMirror(t, s2);
            if (v >= 0.0f) s.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(s2)] = v;
        }
        s.trackInsertBypass[static_cast<size_t>(t)] = trackInsertBypass(t);
    }
    s.delayType = delayType();
    s.reverbType = reverbType();
    auto m = [&](int slot) { return masterMirror_[static_cast<size_t>(slot)].load(std::memory_order_relaxed); };
    float n;
    n = m(0); if (n >= 0.0f) s.delayDivision = kDelayDivisions[choiceIndex(12, n)].beats;
    n = m(1); if (n >= 0.0f) s.delayFeedback = n * 0.95;
    n = m(2); if (n >= 0.0f) s.delayMix = n;
    n = m(3); if (n >= 0.0f) s.reverbSize = n;
    n = m(4); if (n >= 0.0f) s.reverbMix = n;
    n = m(5); if (n >= 0.0f) s.delayDamping = n;
    n = m(6); if (n >= 0.0f) s.reverbDecay = n;
    n = m(7); if (n >= 0.0f) s.reverbDamping = n;
    n = m(8); if (n >= 0.0f) s.masterScSource = static_cast<int>(std::lround(n * 32.0));
    n = m(9); if (n >= 0.0f) s.masterAttack = 0.5 * std::pow(200.0, n);
    n = m(10); if (n >= 0.0f) s.masterRelease = 15.0 * std::pow(80.0, n);
    n = m(11); if (n >= 0.0f) s.masterScHpf = n * 2000.0;
    n = m(12); if (n >= 0.0f) s.masterCompMix = n;
    n = m(13); if (n >= 0.0f) s.masterThreshold = -40.0 + n * 40.0;
    n = m(14); if (n >= 0.0f) s.masterRatio = 1.0 + n * 19.0;
    n = m(15); if (n >= 0.0f) s.masterGain = n * 48.0 - 24.0;
}

}  // namespace expander