#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "Channel.h"
#include "Module.h"
#include "Eq.h"
#include "TrackInsert.h"
#include "Delay.h"
#include "Reverb.h"
#include "Compressor.h"
#include "DeviceProfile.h"
#include "PatternSequencer.h"
#include "SpscRingBuffer.h"

namespace expander {

struct DelayDivision { double beats; const char* label; };
static constexpr DelayDivision kDelayDivisions[12] = {
    {0.125, "1/32"}, {1.0/6.0, "1/16T"}, {0.25, "1/16"}, {1.0/3.0, "1/8T"},
    {0.375, "1/16D"}, {0.5, "1/8"}, {2.0/3.0, "1/4T"}, {0.75, "1/8D"},
    {1.0, "1/4"}, {4.0/3.0, "1/2T"}, {1.5, "1/4D"}, {2.0, "1/2"}
};

struct Session;

// Lightweight POD telemetry frames (trivially copyable, lock-free friendly).
struct StereoFrame {
    float l = 0.0f;
    float r = 0.0f;
};

struct VizNoteEvent {
    uint8_t channel = 0;
    uint8_t note = 0;
    uint8_t velocity = 0;
    uint8_t _pad = 0;
};

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    void prepare(double sampleRate, int maxBlock);
    void setProfile(const DeviceProfile& p) { profile_ = p; }
    const DeviceProfile& profile() const { return profile_; }
    int activeChannels() const { return profile_.activeChannels; }

    // Lock-free telemetry (polled by the UI timer).
    float trackPeak(int track) const;
    float channelPeak(int track) const;
    float masterPeak() const;
    float compGainReduction() const;
    unsigned int noteOnCount() const;
    unsigned int ccCount() const;
    float modulatedParamMirror(int channel, int index) const;
    float paramMirror(int channel, int index) const;
    void setParamMirror(int channel, int index, float v);
    float arpMirror(int channel, int index) const;
    void setArpMirror(int channel, int index, float v);
    void setChannelConfigParam(int ch, int index, double norm);
    float configMirror(int ch, int index) const;
    void setConfigMirror(int ch, int index, float v);
    uint32_t channelNoteCount(int channel) const;

    // Tri per-channel LFO.
    void setChannelLfoParam(int ch, int slot, double norm);
    float lfoMirror(int ch, int slot) const;
    void setLfoMirror(int ch, int slot, float v);
    void setActiveLfoPage(int p) { activeLfoPage_ = std::clamp(p, 0, 2); }
    int activeLfoPage() const { return activeLfoPage_; }
    void setLfoCcLock(bool b) { lfoCcLock_.store(b, std::memory_order_relaxed); }
    bool lfoCcLock() const { return lfoCcLock_.load(std::memory_order_relaxed); }
    uint32_t lfoLockBlockedSeq() const { return lfoLockBlockedSeq_.load(std::memory_order_relaxed); }
    int lfoCcSlot() const { return lfoCcSlot_.load(std::memory_order_relaxed); }
    int lfoCcChannel() const { return lfoCcChannel_.load(std::memory_order_relaxed); }
    uint32_t lfoCcSeq() const { return lfoCcSeq_.load(std::memory_order_relaxed); }
    int lfoTargetDest(int ch, int lfoIdx) const;
    float lfoDepth(int ch, int lfoIdx) const;

    void setModule(int channel, std::unique_ptr<Module> module);
    Module* module(int channel);
    void setChannelParam(int channel, int index, double norm);
    void setChannelArpParam(int channel, int index, double norm);
    void setChannelGain(int channel, double g);
    void setChannelPan(int channel, double p);
    void setChannelSendDelay(int channel, double s);
    void setChannelSendReverb(int channel, double s);

    void setTrackGain(int track, double g);
    void setTrackPan(int track, double p);
    void setTrackLow(int track, double db);
    void setTrackMid(int track, double db);
    void setTrackHigh(int track, double db);
    void setTrackDrive(int track, double amount);
    void setTrackFxType(int track, int type);  // 0=SAT, 1=CRUSH, 2=FOLD
    int trackFxType(int track) const;
    void setTrackSendDelay(int track, double s);
    void setTrackSendReverb(int track, double s);

    // ---- Track Insert FX (Drop-In, 7 types x 8 params) ----
    void setTrackInsertType(int track, int type);
    int trackInsertType(int track) const;
    void setTrackInsertParam(int track, int slot, double norm);  // slot 0..7
    double trackInsertParam(int track, int slot) const;          // normalized 0..1
    float insertMirror(int track, int slot) const;
    void setTrackInsertBypass(int track, bool bypass);
    bool trackInsertBypass(int track) const;

    void setDelayTempo(double bpm);
    void setDelayDivision(double d);
    void setDelayFeedback(double f);
    void setDelayMix(double m);
    void setDelayDamping(double d);
    void setDelayPingPong(bool p);
    void setDelayType(int type);   // 0=Clean, 1=Tape, 2=BBD
    int delayType() const { return delay_.type(); }
    void setReverbSize(double s);
    void setReverbDecay(double d);
    void setReverbMix(double m);
    void setReverbDamping(double d);
    void setReverbType(int type);  // 0=Hall, 1=Spring, 2=Plate
    int reverbType() const { return reverb_.type(); }
    void setMasterThreshold(double db);
    void setMasterRatio(double r);
    void setMasterAttack(double ms);
    void setMasterRelease(double ms);
    void setMasterMakeup(double db);
    void setMasterGain(double db);
    void setMasterScSource(int s);   // 0=MAIN,1..16=TRK,17..32=CH (bypass)
    void setMasterScHpf(double hz);
    void setMasterCompMix(double m);
    int masterScSource() const { return masterScSource_.load(std::memory_order_relaxed); }
    double masterAttackMs() const { return master_.attack(); }
    double masterBpm() const { return internalDelayBpm_; }
    double masterReleaseMs() const { return master_.release(); }
    void setUsbSend(bool on) { usbSend_ = on; }

    // MIDI RX filter: 0 = omni (all channels), 1..16 = only that MIDI channel.
    void setMidiRx(int rx) { midiRx_ = rx; }
    int midiRx() const { return midiRx_; }
    void setCcBank(int bank) { ccBank_ = bank; }
    int ccBank() const { return ccBank_; }
    void setVerbose(bool v) { verbose_ = v; }

    // Context-sensitive CC focus: 0 = SYNTH (pinned to channel module),
    // 1 = SCREEN (follows the active UI tab: TRK FX / MASTER).
    void setCcFocus(int f) { ccFocus_ = f; }
    int ccFocus() const { return ccFocus_; }
    void setCcPickup(bool b) { if (b) resetPickupAll(); ccPickup_.store(b, std::memory_order_relaxed); }
    bool ccPickup() const { return ccPickup_.load(std::memory_order_relaxed); }
    uint32_t pickupBlockedSeq() const { return pickupBlockedSeq_.load(std::memory_order_relaxed); }
    void setActiveTab(int t) { activeTab_ = t; resetPickupAll(); }
    int activeTab() const { return activeTab_; }
    void setSynthPage(int p) { synthPage_ = p; }
    int synthPage() const { return synthPage_.load(std::memory_order_relaxed); }
    void setFocusTrack(int t) { focusTrack_ = t; resetPickupAll(); }
    int focusTrack() const { return focusTrack_; }
    void setTrackFxParam(int slot, double n) {
        applyTrackParam(slot, n);
        if (slot >= 0 && slot < 8) trackLatched_[static_cast<size_t>(focusTrack_.load(std::memory_order_relaxed))][static_cast<size_t>(slot)] = false;
    }
    void setMasterFxParam(int slot, double n) {
        applyMasterParam(slot, n);
        if (slot >= 0 && slot < 16) masterLatched_[static_cast<size_t>(slot)] = false;
    }

    int lastActiveChannel() const { return lastActiveChannel_.load(std::memory_order_relaxed); }
    float fxMirror(int index) const;
    float masterMirror(int index) const;

    // Last SYNTH CC routed to a channel module (for editor page auto-switch).
    int synthCcChannel() const { return synthCcChannel_.load(std::memory_order_relaxed); }
    int synthCcSlot() const { return synthCcSlot_.load(std::memory_order_relaxed); }
    unsigned int synthCcSeq() const { return synthCcSeq_.load(std::memory_order_relaxed); }
    int masterCcSlot() const { return masterCcSlot_.load(std::memory_order_relaxed); }
    unsigned int masterCcSeq() const { return masterCcSeq_.load(std::memory_order_relaxed); }
    // Last ARP / TRK FX CC that actually applied (for editor CC-activity flash).
    // Bumped only after pickup/LFO-lock/OOR gates pass -- same discipline as
    // synthCcSeq_/lfoCcSeq_/masterCcSeq_ above. Relaxed atomics: audio thread
    // stores, UI thread polls at 30 Hz.
    int arpCcChannel() const { return arpCcChannel_.load(std::memory_order_relaxed); }
    int arpCcSlot() const { return arpCcSlot_.load(std::memory_order_relaxed); }
    unsigned int arpCcSeq() const { return arpCcSeq_.load(std::memory_order_relaxed); }
    int trackCcTrack() const { return trackCcTrack_.load(std::memory_order_relaxed); }
    int trackCcSlot() const { return trackCcSlot_.load(std::memory_order_relaxed); }
    unsigned int trackCcSeq() const { return trackCcSeq_.load(std::memory_order_relaxed); }
    unsigned int pageFlipSeq() const { return pageFlipSeq_.load(std::memory_order_relaxed); }
    int lastCcNumber() const { return lastCcNumber_.load(std::memory_order_relaxed); }
    unsigned int programChangeSeq() const { return programChangeSeq_.load(std::memory_order_acquire); }
    int lastProgramChange() const { return lastProgramChange_.load(std::memory_order_relaxed); }
    int lastProgramChannel() const { return lastProgramChannel_.load(std::memory_order_relaxed); }
    // Send status helpers for MASTER tab visibility
    float trackSendDelay(int track) const { return (track >= 0 && track < kNumTracks) ? tracks_[static_cast<size_t>(track)].sendDelay : 0.0f; }
    float trackSendReverb(int track) const { return (track >= 0 && track < kNumTracks) ? tracks_[static_cast<size_t>(track)].sendReverb : 0.0f; }
    bool anySendActive() const {
        for (int i = 0; i < kNumTracks; ++i) {
            if (tracks_[static_cast<size_t>(i)].sendDelay > 0.0f || tracks_[static_cast<size_t>(i)].sendReverb > 0.0f) return true;
        }
        return false;
    }
    // Custom CC map (MIDI learn): bind `cc` to `slot` on `channel` (cc<0 = clear).
    void setSlotCc(int channel, int slot, int cc);
    int slotCc(int channel, int slot) const;

    // trackInputs: 2*kNumTracks pointers (track i: L = [2i], R = [2i+1]).
    void render(float* const* trackInputs, const MidiEvent* midi, int nMidi,
                float* outLocalL, float* outLocalR,
                float* outUsbL, float* outUsbR, int frames);

    // Audition: trigger a single NoteOn/NoteOff on a channel for previewing.
    // Renders one block so the module chain processes the event immediately.
    void auditionNote(int channel, int note, int velocity, bool on);

    void reset();

    // Pattern sequencer (per-track piano roll).
    void setSequencerPlaying(bool p);
    bool isSequencerPlaying() const;
    void setTrackPattern(int track, const TrackPattern& pat);
    const TrackPattern& trackPattern(int track) const;
    TrackPattern& trackPattern(int track);
    int sequencerCurrentStep(int track) const;
    void resetSequencer();
    void requestSequencerFlush(int track);
    void setTrackUserMute(int track, bool m);
    bool trackUserMute(int track) const;
    void setTrackUserSolo(int track, bool s);
    bool trackUserSolo(int track) const;

    // Export all live parameters (from the mirrors) back into a Session.
    void syncToSession(Session& s) const;

    // ---- Recording / visualizer taps (lock-free, no allocation in render) ----
    void setRecordingActive(bool active);  // setting true resets the frame counters
    bool isRecordingActive() const;
    void clearRecordingBuffer();  // only call when recActive_ is false
    size_t popRecordedFrames(StereoFrame* dst, size_t maxFrames);
    uint64_t recordedFrames() const;
    uint64_t droppedRecordFrames() const;
    size_t popVizAudio(StereoFrame* dst, size_t maxFrames);
    size_t popVizNotes(VizNoteEvent* dst, size_t maxEvents);
    double sampleRate() const { return sr_; }

private:
    void applyTrackParam(int slot, double n);
    void applyMasterParam(int slot, double n);
    void dispatchCc(const MidiEvent& ev);
    struct TrackFx {
        double gain = 1.0;
        double pan = 0.0;
        double sendDelay = 0.0;
        double sendReverb = 0.0;
        Eq eq;              // external Digitakt track audio (trackInputs[t])
        TrackInsert insert; // slot-4 insert FX for external tracks (SAT/CRUSH/FOLD)
        Eq synthEq;         // internal synth channels (channels_[t]) -- separate
        TrackInsert synthInsert;  // state so the two paths never interleave
    };

    std::array<Channel, kNumChannels> channels_;
    PatternSequencer sequencer_;
    SpscRingBuffer<MidiEvent> auditionRing_{64};
    std::array<std::atomic<bool>, kNumChannels> userMute_{};
    std::array<std::atomic<bool>, kNumChannels> userSolo_{};
    std::array<float, kNumChannels> trackMuteGain_{};
    std::array<float, kNumChannels> chanMuteGain_{};
    std::array<TrackFx, kNumTracks> tracks_;
    Delay delay_;
    // Session/internal delay tempo; restored when the external MIDI clock
    // goes inactive so the delay never sticks on a stale external BPM.
    double internalDelayBpm_ = 120.0;
    bool delayClockWasActive_ = false;
    // Panic-CC burst guard (audio thread only, plain doubles): param CCs are
    // suppressed for 150 ms after a panic CC on their channel, and globally
    // for 150 ms after a Digitakt double-Stop (two 0xFC within 500 ms).
    double panicGuardUntil_[kNumChannels] = {};
    double globalPanicGuardUntil_ = 0.0;
    uint32_t lastDoubleStopSeqSeen_ = 0;
    Reverb reverb_;
    Compressor master_;
    double masterGain_ = 1.0;
    bool usbSend_ = true;

    std::vector<float> dryL_, dryR_;
    std::vector<float> delayInL_, delayInR_;
    std::vector<float> reverbInL_, reverbInR_;
    std::vector<float> trackL_, trackR_;
    std::vector<float> chanL_, chanR_;
    std::vector<float> scBuf_;  // pre-allocated mono sidechain detector
    std::vector<float> scBypassL_, scBypassR_;  // SCS T*/C* dry-bypass (post-FX)
    std::vector<float> silent_;  // zero buffer for absent track inputs
    std::vector<float> extMixL_, extMixR_;  // mixed external track bus for Granular SRC=EXT
    std::vector<MidiEvent> chanEvents_;
    std::vector<MidiEvent> arpEvents_;  // arpeggiator output (preallocated, RT-safe)
    std::vector<MidiEvent> pendingNoteOffs_;  // deferred same-block NoteOffs (min gate)
    std::vector<MidiEvent> workEvents_;       // merged pending + new (preallocated)
    DeviceProfile profile_;
    double sr_ = 48000.0;
    int maxBlock_ = 512;

    // Telemetry (lock-free atomics).
    std::array<std::atomic<float>, kNumTracks> trackPeak_;
    std::array<std::atomic<float>, kNumTracks> synthPeak_{};
    std::atomic<float> masterPeak_{0.0f};
    std::atomic<float> compGR_{0.0f};
    std::atomic<unsigned int> noteOnCount_{0};
    std::array<std::atomic<uint32_t>, kNumChannels> chNoteCount_{};
    std::atomic<unsigned int> ccCount_{0};
    std::atomic<int> midiRx_{0};
    std::atomic<int> ccBank_{1};
    std::atomic<int> ccFocus_{1};
    std::atomic<int> activeTab_{0};
    std::atomic<int> synthPage_{0};
    std::atomic<int> focusTrack_{0};
    std::atomic<int> lastActiveChannel_{-1};
    std::atomic<int> synthCcChannel_{-1};
    std::atomic<int> synthCcSlot_{-1};
    std::atomic<unsigned int> synthCcSeq_{0};
    std::atomic<int> masterCcSlot_{-1};
    std::atomic<unsigned int> masterCcSeq_{0};
    std::atomic<int> arpCcChannel_{-1};
    std::atomic<int> arpCcSlot_{-1};
    std::atomic<unsigned int> arpCcSeq_{0};
    std::atomic<int> trackCcTrack_{-1};
    std::atomic<int> trackCcSlot_{-1};
    std::atomic<unsigned int> trackCcSeq_{0};
    std::atomic<int> insertCcTrack_{-1};
    std::atomic<int> insertCcSlot_{-1};
    std::atomic<unsigned int> insertCcSeq_{0};
    std::atomic<unsigned int> pageFlipSeq_{0};
    std::atomic<int> lastCcNumber_{-1};
    std::atomic<int> lastProgramChange_{-1};
    std::atomic<int> lastProgramChannel_{-1};
    std::atomic<unsigned int> programChangeSeq_{0};
    std::array<std::array<int, 16>, kNumChannels> ccMap_;

    // CC soft-takeover (pickup) state (audio-thread only, no allocs).
    void resetPickupAll();
    bool isSlotLfoLocked(int ch, bool isTrackFx, int slot) const;
    std::atomic<bool> ccPickup_{false};
    std::atomic<uint32_t> pickupBlockedSeq_{0};
    std::array<std::array<bool, 16>, kNumChannels> paramLatched_{};
    std::array<std::array<bool, 24>, kNumChannels> lfoLatched_{};
    std::array<std::array<bool, 8>, kNumChannels> arpLatched_{};
    std::array<std::array<bool, 8>, kNumTracks> trackLatched_{};
    std::array<std::array<bool, 8>, kNumTracks> insertLatched_{};
    std::array<bool, 16> masterLatched_{};
    std::array<std::array<bool, 128>, kNumChannels> hasLastCc_{};
    std::array<std::array<float, 128>, kNumChannels> lastCcSeen_{};  // custom CC per slot (-1 = default)
    bool verbose_ = false;
    std::array<std::array<std::atomic<float>, 16>, kNumChannels> paramMirror_;
    std::array<std::array<std::atomic<float>, 16>, kNumChannels> modParamMirror_;
    std::array<std::array<std::atomic<float>, 8>, kNumChannels> arpMirror_;
    std::array<std::array<std::atomic<float>, 8>, kNumChannels> configMirror_;
    std::array<std::array<std::atomic<float>, 8>, kNumTracks> trackMirror_;
    std::array<std::array<std::atomic<float>, 8>, kNumTracks> insertMirror_;  // track insert FX params
    std::array<std::atomic<bool>, kNumTracks> insertBypass_;
    std::array<std::atomic<float>, 16> masterMirror_;
    std::atomic<int> masterScSource_{0};

    // Dual LFO mirror + lock + non-destructive base tracking.
    std::array<std::array<std::atomic<float>, 24>, kNumChannels> lfoMirror_;
    std::atomic<bool> lfoCcLock_{false};
    std::atomic<uint32_t> lfoLockBlockedSeq_{0};
    std::atomic<int> lfoCcSlot_{-1};
    std::atomic<int> lfoCcChannel_{-1};
    std::atomic<uint32_t> lfoCcSeq_{0};
    int activeLfoPage_ = 0;  // 0 = LFO 1, 1 = LFO 2, 2 = LFO 3
    float baseParam_[kNumChannels][16]{};
    float baseTrack_[kNumTracks][8]{};
    uint16_t prevSynthModMask_[kNumChannels]{};
    uint8_t prevTrackModMask_[kNumTracks]{};

    // Recording / visualizer taps (pre-allocated; never allocate in render()).
    SpscRingBuffer<StereoFrame> recBuf_{262144};      // ~5.46 s @ 48 kHz
    SpscRingBuffer<StereoFrame> vizAudioBuf_{4096};
    SpscRingBuffer<VizNoteEvent> vizNoteBuf_{256};
    std::atomic<bool> recActive_{false};
    std::atomic<uint64_t> recFrames_{0};
    std::atomic<uint64_t> recDroppedFrames_{0};
};

}  // namespace expander