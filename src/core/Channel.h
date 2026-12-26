#pragma once

#include <memory>
#include <vector>

#include "Module.h"
#include "Arpeggiator.h"
#include "ModLfo.h"

namespace expander {

class Channel {
public:
    Channel();
    ~Channel();

    void setModule(std::unique_ptr<Module> module);
    Module* module() const { return std::atomic_load(&module_).get(); }
    // Audio-thread-safe: returns a copy that keeps the module alive for the block.
    std::shared_ptr<Module> modulePtr() const { return std::atomic_load(&module_); }

    void setParam(int index, double norm);
    void setConfigParam(int index, double norm);
    void setArpParam(int index, double norm) { arp_.setParam(index, norm); }
    Arpeggiator& arp() { return arp_; }
    ModLfo& lfos(int i) { return lfos_[static_cast<size_t>(i)]; }
    const ModLfo& lfos(int i) const { return lfos_[static_cast<size_t>(i)]; }
    // Run the arpeggiator over this channel's events; returns the generated event count.
    int arpProcess(const MidiEvent* evts, int n, MidiEvent* out, int outCap, int frames) {
        return arp_.process(evts, n, out, outCap, frames);
    }
    bool supportsArp() const { return module() != nullptr && module()->supportsArp(); }
    bool arpEnabled() const { return arp_.enabled(); }
    void setArpInternalBpm(double bpm) { arp_.setInternalBpm(bpm); }
    bool arpCycleTriggered() const { return arp_.cycleStartTriggered(); }
    void setGain(double g) { gain_ = g; }
    void setPan(double p) { pan_ = p; }
    double gain() const { return gain_; }
    double pan() const { return pan_; }

    void setSendDelay(double s) { sendDelay_ = s; }
    void setSendReverb(double s) { sendReverb_ = s; }
    double sendDelay() const { return sendDelay_; }
    double sendReverb() const { return sendReverb_; }

    void prepare(double sampleRate, int maxBlock);
    void process(const MidiEvent* evts, int n,
                 const float* inL, const float* inR,
                 float* L, float* R, int frames);
    void reset();
    // Silence active voices/notes and reset the arpeggiator WITHOUT touching
    // LFO state. Used on MIDI panic (CC 120/121/123) so a Digitakt stop burst
    // cannot disturb LFO phase/hold; full LFO reset stays in reset() above
    // (init / session restore / explicit reset only).
    void panicNotes();

private:
    std::shared_ptr<Module> module_;
    Arpeggiator arp_;
    ModLfo lfos_[3];
    std::vector<MidiEvent> arpEvents_;
    double gain_ = 1.0;
    double pan_ = 0.0;
    double sendDelay_ = 0.0;
    double sendReverb_ = 0.0;
    std::vector<float> tmpL_;
    std::vector<float> tmpR_;
};

}  // namespace expander