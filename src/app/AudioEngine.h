#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "Channel.h"
#include "Module.h"
#include "Eq.h"
#include "Drive.h"
#include "Delay.h"
#include "Reverb.h"
#include "Compressor.h"
#include "DeviceProfile.h"

namespace expander {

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
    float masterPeak() const;
    float compGainReduction() const;
    unsigned int noteOnCount() const;
    unsigned int ccCount() const;
    float paramMirror(int channel, int index) const;
    void setParamMirror(int channel, int index, float v);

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
    void setTrackSendDelay(int track, double s);
    void setTrackSendReverb(int track, double s);

    void setDelayTempo(double bpm);
    void setDelayDivision(double d);
    void setDelayFeedback(double f);
    void setDelayMix(double m);
    void setReverbSize(double s);
    void setReverbDecay(double d);
    void setReverbMix(double m);
    void setMasterThreshold(double db);
    void setMasterRatio(double r);
    void setMasterAttack(double ms);
    void setMasterRelease(double ms);
    void setMasterMakeup(double db);
    void setMasterGain(double db);
    void setMasterScSource(int s);   // 0=MAIN, 1..16=TRK, 17..32=CH
    void setMasterScHpf(double hz);
    void setMasterCompMix(double m);
    int masterScSource() const { return masterScSource_.load(std::memory_order_relaxed); }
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
    void setActiveTab(int t) { activeTab_ = t; }
    int activeTab() const { return activeTab_; }
    void setSynthPage(int p) { synthPage_ = p; }
    int synthPage() const { return synthPage_.load(std::memory_order_relaxed); }
    void setFocusTrack(int t) { focusTrack_ = t; }
    int focusTrack() const { return focusTrack_; }
    void setTrackFxParam(int slot, double n) { applyTrackParam(slot, n); }
    void setMasterFxParam(int slot, double n) { applyMasterParam(slot, n); }

    int lastActiveChannel() const { return lastActiveChannel_.load(std::memory_order_relaxed); }
    float fxMirror(int index) const;
    float masterMirror(int index) const;

    // Last SYNTH CC routed to a channel module (for editor page auto-switch).
    int synthCcChannel() const { return synthCcChannel_.load(std::memory_order_relaxed); }
    int synthCcSlot() const { return synthCcSlot_.load(std::memory_order_relaxed); }
    unsigned int synthCcSeq() const { return synthCcSeq_.load(std::memory_order_relaxed); }
    unsigned int pageFlipSeq() const { return pageFlipSeq_.load(std::memory_order_relaxed); }
    int lastCcNumber() const { return lastCcNumber_.load(std::memory_order_relaxed); }
    // Custom CC map (MIDI learn): bind `cc` to `slot` on `channel` (cc<0 = clear).
    void setSlotCc(int channel, int slot, int cc);
    int slotCc(int channel, int slot) const;

    // trackInputs: 2*kNumTracks pointers (track i: L = [2i], R = [2i+1]).
    void render(float* const* trackInputs, const MidiEvent* midi, int nMidi,
                float* outLocalL, float* outLocalR,
                float* outUsbL, float* outUsbR, int frames);

    void reset();

private:
    void applyTrackParam(int slot, double n);
    void applyMasterParam(int slot, double n);
    void dispatchCc(const MidiEvent& ev);
    struct TrackFx {
        double gain = 1.0;
        double pan = 0.0;
        double sendDelay = 0.0;
        double sendReverb = 0.0;
        Eq eq;
        Drive drive;
    };

    std::array<Channel, kNumChannels> channels_;
    std::array<TrackFx, kNumTracks> tracks_;
    Delay delay_;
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
    std::vector<float> silent_;  // zero buffer for absent track inputs
    std::vector<MidiEvent> chanEvents_;
    std::vector<MidiEvent> arpEvents_;  // arpeggiator output (preallocated, RT-safe)
    std::vector<MidiEvent> pendingNoteOffs_;  // deferred same-block NoteOffs (min gate)
    std::vector<MidiEvent> workEvents_;       // merged pending + new (preallocated)
    DeviceProfile profile_;
    double sr_ = 48000.0;
    int maxBlock_ = 512;

    // Telemetry (lock-free atomics).
    std::array<std::atomic<float>, kNumTracks> trackPeak_;
    std::atomic<float> masterPeak_{0.0f};
    std::atomic<float> compGR_{0.0f};
    std::atomic<unsigned int> noteOnCount_{0};
    std::atomic<unsigned int> ccCount_{0};
    std::atomic<int> midiRx_{0};
    std::atomic<int> ccBank_{1};
    std::atomic<int> ccFocus_{0};
    std::atomic<int> activeTab_{0};
    std::atomic<int> synthPage_{0};
    std::atomic<int> focusTrack_{0};
    std::atomic<int> lastActiveChannel_{-1};
    std::atomic<int> synthCcChannel_{-1};
    std::atomic<int> synthCcSlot_{-1};
    std::atomic<unsigned int> synthCcSeq_{0};
    std::atomic<unsigned int> pageFlipSeq_{0};
    std::atomic<int> lastCcNumber_{-1};
    std::array<std::array<int, 16>, kNumChannels> ccMap_;  // custom CC per slot (-1 = default)
    bool verbose_ = false;
    std::array<std::array<std::atomic<float>, 16>, kNumChannels> paramMirror_;
    std::array<std::atomic<float>, 8> fxMirror_;
    std::array<std::atomic<float>, 16> masterMirror_;
    std::atomic<int> masterScSource_{0};
};

}  // namespace expander