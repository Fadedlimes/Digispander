#include "ExpanderEditor.h"
#include "ExpanderEditorInternal.h"

#include "ModuleRegistry.h"
#include "MidiClock.h"
#include "ParameterMap.h"
#include "TrackInsert.h"
#include "viz/VizRegistry.h"
#include "strata/StrataModule.h"
#include "granular/GranularModule.h"
#include "SessionRecorder.h"

namespace expander {

ExpanderEditor::ExpanderEditor(AudioEngine& engine, Session& session, MidiRingBuffer& midi,
                               AudioBackend& audio, MidiInputRouter& midiIn,
                               SessionRecorder& recorder)
    : engine_(engine), session_(session), midi_(midi), audio_(audio), midiIn_(midiIn),
      recorder_(recorder) {
    fb_.assign(static_cast<size_t>(kVW) * kVH, false);
    img_ = juce::Image(juce::Image::RGB, kVW, kVH, true);
    setMouseCursor(juce::MouseCursor::NormalCursor);
    setWantsKeyboardFocus(true);
    viz_.setAutoCycle(session_.vizAutoQueue);
    viz_.setCycleIntervalSec(session_.vizIntervalSec);
    if (!session_.vizQueue.empty()) viz_.setQueueIds(session_.vizQueue);
    if (!viz_.setActiveId(session_.vizId.empty() ? "gol" : session_.vizId)) viz_.setActiveId("gol");
    perfLastPcSeq_ = engine_.programChangeSeq();
    perfLastClockResetSeq_ = g_midiClock.resetSeq.load(std::memory_order_relaxed);
    perfLastTimerSec_ = juce::Time::getMillisecondCounterHiRes() * 0.001;
    loadPerfSet(session_.activePerfSetName.empty() ? std::string("DEFAULT") : session_.activePerfSetName);
    startTimerHz(30);
    setSize(kVW * 2, kVH * 2);
    ccFocusScreen_ = session_.ccFocus;
    usbSend_ = session_.usbSend;
    engine_.setCcPickup(session_.ccPickup);
    tab_ = std::clamp(session_.activeTab, 0, 4);
    selectedChannel_ = std::clamp(session_.selectedChannel, 0, kNumChannels - 1);
    selectedTrack_ = std::clamp(session_.selectedTrack, 0, kNumTracks - 1);
    engine_.setCcFocus(ccFocusScreen_ ? 1 : 0);
    engine_.setActiveTab(uiTabToEngineTab(tab_));
    engine_.setFocusTrack(selectedTrack_);
    installStrataUserLibrary(selectedChannel_);
}

ExpanderEditor::~ExpanderEditor() { stopTimer(); }

int ExpanderEditor::vx(int windowX) const {
    if (destW_ <= 0) return 0;
    return (windowX - ox_) * kVW / destW_;
}

int ExpanderEditor::vy(int windowY) const {
    if (destH_ <= 0) return 0;
    return (windowY - oy_) * kVH / destH_;
}

void ExpanderEditor::addHit(int x, int y, int w, int h, int action, int arg) {
    hits_.push_back(Hit{x, y, w, h, action, arg});
}

void ExpanderEditor::debugConfigure(int tab, int page, int masterPage, int channel, const juce::String& moduleId) {
    if (channel >= 0 && channel < session_.profile.activeChannels) selectedChannel_ = channel;
    if (!moduleId.isEmpty()) {
        auto mod = createModule(moduleId.toStdString());
        if (mod != nullptr) {
            engine_.setModule(selectedChannel_, std::move(mod));
            session_.channelModule[static_cast<size_t>(selectedChannel_)] = moduleId.toStdString();
            for (int i = 0; i < 16; ++i) {
                const float v = engine_.paramMirror(selectedChannel_, i);
                session_.channelParam[static_cast<size_t>(selectedChannel_)]
                                  [static_cast<size_t>(i)] = (v < 0.0f) ? 0.5f : v;
            }
        }
    }
    tab_ = std::clamp(tab, 0, 5);
    page_ = std::clamp(page, 0, pageCount() - 1);
    masterPage_ = std::clamp(masterPage, 0, 1);
    if (masterPage_ == 1) engine_.setMasterScSource(1);
    engine_.setActiveTab(uiTabToEngineTab(tab_));
    engine_.setSynthPage(page_);
    engine_.setFocusTrack(selectedTrack_);
    repaint();
}

int ExpanderEditor::pageCount() const {
    const Module* m = engine_.module(selectedChannel_);
    if (tab_ == 1 && m != nullptr && m->numConfigParams() > 0) return 3;
    return 2;
}

void ExpanderEditor::cyclePage(int dir) {
    const int pc = pageCount();
    page_ = (page_ + dir % pc + pc) % pc;
    engine_.setSynthPage(std::min(page_, 1));
}

int ExpanderEditor::currentMachineChoice() const {
    const Module* m = engine_.module(selectedChannel_);
    if (m == nullptr) return 0;
    const int mSlot = m->machineChoiceParamIndex();
    if (mSlot < 0 || mSlot >= 16) return 0;
    float v = engine_.paramMirror(selectedChannel_, mSlot);
    if (v < 0.0f)
        v = static_cast<float>(session_.channelParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(mSlot)]);
    return choiceIndex(m->params()[static_cast<size_t>(mSlot)].numChoices, v);
}

juce::String ExpanderEditor::choiceLabel(const ParamSpec& ps, float v) const {
    const juce::String id = ps.name;
    const int idx = choiceIndex(ps.numChoices > 0 ? ps.numChoices : choiceCount(id.toStdString()), v);
    if (ps.choices != nullptr && ps.numChoices > 0) {
        const int i = std::clamp(idx, 0, ps.numChoices - 1);
        return juce::String(ps.choices[static_cast<size_t>(i)]);
    }
    if (id == "WAVE" || id == "Wave" || id == "Waveform")
        return juce::StringArray{"SAW", "SQR", "TRI"}[std::min(2, idx)];
    if (id == "VOICES")
        return juce::StringArray{"1", "3", "5", "7"}[std::min(3, idx)];
    if (id == "Mode")
        return juce::StringArray{"606", "707", "808", "909"}[std::min(3, idx)];
    if (id == "Voice")
        return juce::StringArray{"KICK", "SNARE", "HAT", "RIDE", "TOM", "CRASH"}[std::min(5, idx)];
    if (id == "CURVE")
        return juce::StringArray{"SAW", "SQR", "PULSE", "DBL", "HALF", "RES"}[std::min(5, idx)];
    if (id == "SRC")
        return idx == 0 ? juce::String("INT") : (idx == 17 ? juce::String("EXT") : ("TRK" + juce::String(idx)));
    if (id == "FREEZE")
        return juce::String(juce::StringArray{"LIVE", "THRU", "FRZ"}[std::min(2, idx)]);
    if (id == "OPS")
        return idx == 0 ? juce::String("3OP") : juce::String("4OP");
    if (id == "ALGO")
        return juce::String(juce::StringArray{"3:SER", "3:BRCH", "3:DUAL", "3:PAR", "4:SER", "4:DUAL", "4:BRCH", "4:PAR"}[std::min(7, idx)]);
    if (id.contains("RATIO")) {
        static const char* kR[10] = {"x0.5","x1.0","x1.5","x2.0","x3.0","x4.0","x5.0","x6.0","x7.0","x8.0"};
        return kR[std::min(9, ratioIndex(v))];
    }
    if (id == "Ops")
        return juce::StringArray{"3OP", "4OP"}[std::min(1, idx)];
    if (id == "Algorithm" || id == "Sync" || id == "Reverse")
        return (v < 0.5f) ? juce::String("A") : juce::String("B");
    if (id == "Unison")
        return juce::String(juce::StringArray{"1", "2", "3", "3"}[std::min(3, idx)]);
    return juce::String(juce::StringArray{"A", "B", "C", "D"}[std::min(3, idx)]);
}

juce::String ExpanderEditor::valueReadout(const ParamSpec& ps, float v) const {
    if (ps.hint == WidgetHint::Choice || ps.hint == WidgetHint::AlgoDiagram || ps.hint == WidgetHint::PdCurve)
        return choiceLabel(ps, v);
    const double val = ps.min + (ps.max - ps.min) * v;
    if (ps.bipolar)
        return juce::String(val, 1);
    if (ps.max <= 2.0)
        return juce::String(val, 2);
    if (ps.hint == WidgetHint::Level)
        return juce::String(v, 2);
    if (ps.max >= 100.0)
        return juce::String(static_cast<int>(std::round(val)));
    return juce::String(val, 1);
}

void ExpanderEditor::timerCallback() {
    noteFlash_ *= 0.7f;
    for (int i = 0; i < 16; ++i) chNoteFlash_[i] *= 0.7f;
    {
        auto decayFlash = [](float* a, int n) {
            for (int i = 0; i < n; ++i) {
                a[i] *= 0.72f;
                if (a[i] < 0.04f) a[i] = 0.0f;
            }
        };
        decayFlash(ccFlashSynth_, 16);
        decayFlash(ccFlashArp_, 8);
        decayFlash(ccFlashLfo_, 16);
        decayFlash(ccFlashTrk_, 8);
        decayFlash(ccFlashMaster_, 16);
    }
    session_.activeTab = tab_;
    session_.selectedChannel = selectedChannel_;
    session_.selectedTrack = selectedTrack_;
    if (hotkeyCountdown_ > 0) --hotkeyCountdown_;
    ++recTick_;
    const bool recNow = recorder_.isRecording();
    if (wasRecording_ && !recNow) recFeedback_ = 75;
    wasRecording_ = recNow;
    if (recFeedback_ > 0) --recFeedback_;
    const uint32_t pb = engine_.pickupBlockedSeq();
    if (pb != lastPickupBlocked_) { lastPickupBlocked_ = pb; pkpWait_ = 15; }
    if (pkpWait_ > 0) --pkpWait_;
    const uint32_t lb = engine_.lfoLockBlockedSeq();
    if (lb != lastLfoLockBlocked_) { lastLfoLockBlocked_ = lb; lfoLockToast_ = 24; }
    if (lfoLockToast_ > 0) --lfoLockToast_;
    const bool modalOpen = choicePopup_.open || presetBrowser_ || ioModal_ || mapModal_ || vizModal_ || optModal_ || palModal_ || help_ || strataUserModal_;
    if (strataUserAuditionTicks_ > 0) {
        --strataUserAuditionTicks_;
        if (strataUserAuditionTicks_ == 0)
            engine_.auditionNote(selectedChannel_, 60, 0, false);
        repaint();
    }
    if (seqAuditionTicks_ > 0) {
        --seqAuditionTicks_;
        if (seqAuditionTicks_ == 0 && seqAuditionPitch_ >= 0) {
            engine_.auditionNote(selectedChannel_, seqAuditionPitch_, 0, false);
            seqAuditionPitch_ = -1;
        }
    }
    const uint32_t lseq = engine_.lfoCcSeq();
    if (lseq != lastLfoCcSeq_) { lastLfoCcSeq_ = lseq; const int s = engine_.lfoCcSlot(); const int ch = engine_.lfoCcChannel(); if (ch == selectedChannel_ && s >= 0 && s < 24) ccFlashLfo_[s] = 1.0f; if (!modalOpen && tab_ == 3 && ch == selectedChannel_ && s >= 0 && s < 24) { lfoPage_ = s / 8; engine_.setActiveLfoPage(lfoPage_); } }
    {
        VizNoteEvent notes[64];
        size_t nNotes;
        while ((nNotes = engine_.popVizNotes(notes, 64)) > 0)
            viz_.pushNotes(notes, nNotes);
        constexpr int kMaxVizFramesPerTick = 8 * 512;
        int drained = 0;
        StereoFrame audio[512];
        size_t nAudio;
        while (drained < kMaxVizFramesPerTick &&
               (nAudio = engine_.popVizAudio(audio, 512)) > 0) {
            viz_.pushAudio(audio, nAudio, engine_.sampleRate());
            drained += static_cast<int>(nAudio);
        }
        viz_.step(1.0f / 30.0f);
    }
    const Module* modt = engine_.module(selectedChannel_);
    if (tab_ == 1 && page_ == 0 && modt != nullptr && std::string(modt->id()) == "strata") repaint();
    const int nPips = pageCount();
    if (page_ >= nPips) page_ = nPips - 1;
    engine_.setSynthPage(page_);
    const int seenCc = engine_.lastCcNumber();
    if (seenCc != lastSeenCc_) {
        lastSeenCc_ = seenCc;
        if (mapLearn_ && seenCc >= 0) {
            engine_.setSlotCc(selectedChannel_, mapIndex_, seenCc);
            session_.customCcMap[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(mapIndex_)] = seenCc;
            mapLearn_ = false;
        }
    }
    const unsigned int pf = engine_.pageFlipSeq();
    if (pf != lastPageFlip_) { lastPageFlip_ = pf; if (tab_ == 1 && !modalOpen) page_ ^= 1; }
    const unsigned int seq = engine_.synthCcSeq();
    if (seq != lastSynthCcSeq_) {
        lastSynthCcSeq_ = seq;
        const int ch = engine_.synthCcChannel();
        const int slot = engine_.synthCcSlot();
        if (ch == selectedChannel_ && slot >= 0 && slot < 16) ccFlashSynth_[slot] = 1.0f;
        if (!modalOpen && tab_ == 1 && ch == selectedChannel_ && slot >= 0 && slot < 16)
            page_ = (slot < 8) ? 0 : 1;
    }
    const unsigned int mseq = engine_.masterCcSeq();
    if (mseq != lastMasterCcSeq_) {
        lastMasterCcSeq_ = mseq;
        const int slot = engine_.masterCcSlot();
        if (slot >= 0 && slot < 16) ccFlashMaster_[slot] = 1.0f;
        if (!modalOpen && tab_ == 5 && slot >= 0 && slot < 16) masterPage_ = (slot < 8) ? 0 : 1;
    }
    const unsigned int aseq = engine_.arpCcSeq();
    if (aseq != lastArpCcSeq_) {
        lastArpCcSeq_ = aseq;
        const int ch = engine_.arpCcChannel();
        const int slot = engine_.arpCcSlot();
        if (ch == selectedChannel_ && slot >= 0 && slot < 8) ccFlashArp_[slot] = 1.0f;
    }
    const unsigned int tseq = engine_.trackCcSeq();
    if (tseq != lastTrackCcSeq_) {
        lastTrackCcSeq_ = tseq;
        const int trk = engine_.trackCcTrack();
        const int slot = engine_.trackCcSlot();
        if (trk == selectedTrack_ && slot >= 0 && slot < 8) ccFlashTrk_[slot] = 1.0f;
    }
    if (flw_) {
        const int c = engine_.lastActiveChannel();
        if (c >= 0 && c != lastFlwChannel_ && c < session_.profile.activeChannels) {
            selectedChannel_ = c;
            selectedTrack_ = c;
            engine_.setFocusTrack(selectedTrack_);
            lastFlwChannel_ = c;
        }
    }
    if (MidiInputRouter::verbose()) {
        static int tick = 0;
        if (++tick % 50 == 0) {
            std::fprintf(stderr, "[diag] trk peaks:");
            for (int t = 0; t < 4; ++t) std::fprintf(stderr, " T%d=%.3f", t + 1, engine_.trackPeak(t));
            std::fprintf(stderr, "\n");
            for (int c = 0; c < 16; ++c) {
                Module* m = engine_.module(c);
                if (m && std::string(m->id()) == "granular") {
                    auto* g = static_cast<GranularModule*>(m);
                    std::fprintf(stderr, "[diag] granular ch%d src=%d mode=%d grains=%d in=%.3f buf=%.3f out=%.3f\n",
                                 c + 1, g->srcIndex(), g->mode(), g->activeGrains(), g->inPeak(), g->bufPeak(), g->outPeak());
                }
            }
        }
    }
    stepPerformanceClock();
    if (tab_ == 5 && engine_.isSequencerPlaying()) repaint();
    if (tab_ == 1 && !perfMode_) {
        bool anyLfo = false;
        for (int li = 0; li < 3; ++li) if (std::fabs(engine_.lfoDepth(selectedChannel_, li)) > 0.001f) anyLfo = true;
        if (anyLfo) repaint();
    }
    if (perfRunning_ || !perfQueue_.empty()) repaint();
    repaint();
}

void ExpanderEditor::visibilityChanged() {
    if (isShowing()) grabKeyboardFocus();
}

void ExpanderEditor::resized() {
    repaint();
}

}  // namespace expander
