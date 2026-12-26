#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

#include "AudioEngine.h"
#include "Session.h"
#include "AudioBackend.h"
#include "MidiInputRouter.h"
#include "MidiRingBuffer.h"
#include "Module.h"
#include "PerformanceSet.h"
#include "PixelVisualizer.h"

namespace expander {

class SessionRecorder;

// Minimal 1-bit monochrome pixel-art prototype UI. Integer-scaled crisp canvas,
// dark background + single foreground colour with inverted highlight bars.
class ExpanderEditor : public juce::Component,
                       private juce::Timer {
public:
    // Virtual canvas geometry.  kMainH is the original 360px UI; kVH adds the
    // utility strip (y=360..375) and the Visualizer Dock stage (y=376..455).
    // Everything in y=0..kMainH-1 keeps its old coordinates.
    static constexpr int kVW = 480;
    static constexpr int kMainH = 360;
    static constexpr int kVH = 456;

    ExpanderEditor(AudioEngine& engine, Session& session, MidiRingBuffer& midi,
                   AudioBackend& audio, MidiInputRouter& midiIn, SessionRecorder& recorder);
    ~ExpanderEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void debugMouseDown(int x, int y) { handleMouseDown(x, y); }
    bool debugChoicePopupOpen() const { return choicePopup_.open; }
    bool debugOptModalOpen() const { return optModal_; }
    bool debugPalModalOpen() const { return palModal_; }
    void debugSetOptCursor(int v) { optCursor_ = v; }
    void debugSetOptModal(bool v) { optModal_ = v; }
    void debugSetPalModal(bool v) { palModal_ = v; }
    void debugApplyChoicePopup(int idx) { applyChoicePopup(idx); }
    int  debugChoicePopupNumItems() const { return choicePopup_.numItems; }
    int  debugChoicePopupAbsSlot() const { return choicePopup_.absSlot; }
    int  debugChoicePopupTab() const { return choicePopup_.tab; }
    int  debugChoicePopupPx() const { return choicePopup_.px; }
    int  debugChoicePopupPy() const { return choicePopup_.py; }
    int  debugChoicePopupPw() const { return choicePopup_.pw; }
    int  debugChoicePopupPh() const { return choicePopup_.ph; }
    int  debugChoicePopupCols() const { return choicePopup_.cols; }
    int  debugChoicePopupColW() const { return choicePopup_.colW; }
    int  debugChoicePopupRowH() const { return choicePopup_.rowH; }
    int  debugChoicePopupHoverIdx() const { return choicePopup_.hoverIdx; }
    const std::vector<bool>& debugFb() const { return fb_; }
    void handleMouseDown(int x, int y);
    void mouseMove(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

    // Debug/screenshot hook: set the initial view (tab/page/channel/module).
    void debugConfigure(int tab, int page, int masterPage, int channel, const juce::String& moduleId);
    void debugCycleModule() { handleHit(H_MODULE, 0); }
    void debugOpenPresetBrowser() { openPresetBrowser(); }
    void debugOpenIoModal() { openIoModal(); }
    void debugShowHelp() { help_ = true; }
    void debugOpenMap() { openMapModal(); }
    void debugSetMode(int m) { session_.profile = DeviceProfile::forMode(static_cast<DeviceMode>(m)); engine_.setProfile(session_.profile); }
    void debugSetParam(int i, double v) { engine_.setChannelParam(selectedChannel_, i, v); engine_.setParamMirror(selectedChannel_, i, v); }
    void debugSetLfoPage(int p) { lfoPage_ = p; }
    void debugSetFxPage(int p) { fxPage_ = p; engine_.setActiveTab(uiTabToEngineTab(tab_)); }
    int  debugFocusLevel() const { return focusLevel_; }
    int  debugGridRow() const { return gridRow_; }
    int  debugGridCol() const { return gridCol_; }
    int  debugTracksFocus() const { return tracksFocus_; }
    int  debugGetFocusLevel() const { return focusLevel_; }
    int  debugGetGridRow() const { return gridRow_; }
    int  debugGetGridCol() const { return gridCol_; }
    void debugTimerTick() { timerCallback(); }  // deterministic 30 Hz tick for tests
    bool debugPerfMode() const { return perfMode_; }
    bool debugBpmEditing() const { return bpmEditing_; }
    void debugSetBpmEditing(bool v) { bpmEditing_ = v; bpmInput_.clear(); }
    bool debugPalModal() const { return palModal_; }
    bool debugMapModal() const { return mapModal_; }
    bool debugProjectBrowser() const { return projectBrowser_; }
    void debugCloseProjectBrowser() { closeProjectBrowser(); }
    void debugClosePerfSetBrowser() { closePerfSetBrowser(); }
    int debugPerfActiveSlot() const { return perfActiveSlot_; }
    int debugSeqPage() const { return seqPage_; }
    int debugSeqOctave() const { return seqOctave_; }
    int debugSeqCursorPitch() const { return seqCursorPitch_; }
    void debugSeqSetPage(int p) { seqPage_ = std::clamp(p, 0, 3); }
    void debugSeqSetOctave(int o) { seqOctave_ = std::clamp(o, 0, 9); }
    int debugPerfQueuedSlot() const { return perfQueue_.empty() ? -1 : perfQueue_.front(); }
    int debugPerfQueueSize() const { return static_cast<int>(perfQueue_.size()); }
    bool debugPerfHasPreload(int slot) const { return (slot>=0 && slot<16) ? perfHasPreload_[static_cast<size_t>(slot)] : false; }
    double debugPerfTotalBeats() const { return perfTotalBeats_; }
    double debugPerfTargetLaunchBeat() const { return perfTargetLaunchBeat_; }
    void debugAssignPerfSlot(int slot, const std::string& projectName, PerfQuantize q = PerfQuantize::Bar1, PerfFollowAction f = PerfFollowAction::Hold, int bars = 4);
    void debugStepPerf() { stepPerformanceClock(); }
    void debugQueuePerfSlot(int slot) { queuePerfSlot(slot); }
    float debugCcFlashSynth(int s) const { return (s >= 0 && s < 16) ? ccFlashSynth_[s] : 0.0f; }
    float debugCcFlashArp(int s) const { return (s >= 0 && s < 8) ? ccFlashArp_[s] : 0.0f; }
    float debugCcFlashLfo(int s) const { return (s >= 0 && s < 24) ? ccFlashLfo_[s] : 0.0f; }
    float debugCcFlashTrk(int s) const { return (s >= 0 && s < 8) ? ccFlashTrk_[s] : 0.0f; }
    float debugCcFlashMaster(int s) const { return (s >= 0 && s < 16) ? ccFlashMaster_[s] : 0.0f; }

private:
    void timerCallback() override;

    // 1-bit drawing helpers (virtual pixel coordinates).
    void clear();
    void px(int x, int y);
    void rect(int x, int y, int w, int h);
    void hline(int x, int y, int w);
    void vline(int x, int y, int h);
    void bar(int x, int y, int w, int h, float value01);
    void chamfer(int x, int y, int w, int h);
    void dither(int x, int y, int w, int h, int level);
    void shadow(int x, int y, int w, int h);
    void clearBox(int x, int y, int w, int h);
    void icon(int x, int y, const unsigned char* data);
    void text(int x, int y, const juce::String& s, int scale = 1);
    void textInv(int x, int y, const juce::String& s, int scale = 1);  // dark cutout on filled box
    void present(juce::Graphics& g);

    // Reactive widgets.
    void drawWidget(WidgetHint hint, int x, int y, int w, int h, float v, int paramIndex);
    // 1-bit CC-activity highlight for one parameter cell (flash > 0.04f):
    // ONLY the crisp 4 px outer corner L-brackets, 2 px outside the widget
    // box -- drawCcFlash on standard 4x2 grids (widget at (x, y+12, 108x60)),
    // drawCcFlashStrata on strataPageA 2x4 cells (widget at (cx, cy+10, 110x32)).
    // All drawing via px/hline/vline (bounds-checked in px()).
    void drawCcFlash(float flash, int x, int y);
    void drawCcFlashStrata(float flash, int cx, int cy);
    void drawPdCurve(int x, int y, int w, int h, int type, double amount);
    void drawChoiceLabel(int x, int y, int w, int h, const juce::String& label);
    void drawLfoWave(int x, int y, int w, int h, int wave, double phaseNorm = 0.0);
    juce::String choiceLabel(const ParamSpec& ps, float v) const;
    juce::String valueReadout(const ParamSpec& ps, float v) const;
    int currentMachineChoice() const;

    // >4-item Choice dropdown popup (message thread only).
    struct ChoicePopup {
        bool open = false;
        int anchorX = 0, anchorY = 0, anchorW = 0, anchorH = 0;
        int numItems = 0, selectedIdx = 0, hoverIdx = -1;
        int tab = 0;      // 0 SYNTH, 1 ARP, 2 LFO, 3 MASTER
        int absSlot = 0;  // absolute param/lfo/master slot
        int channel = 0;
        int px = 0, py = 0, pw = 0, ph = 0, cols = 0, colW = 0, rowH = 12;
        std::vector<juce::String> labels;
    };
    ChoicePopup choicePopup_;
    bool tryOpenChoicePopup(int tab, int slot, int ax, int ay, int aw, int ah);
    bool tryOpenModulePopup(int ax, int ay, int aw, int ah);
    void applyChoicePopup(int idx);
    void drawChoicePopup();
    // Install the persisted per-user wavetable onto any Strata module on the
    // given channel (message thread; setLibrary is atomic, no audio-thread lock).
    void installStrataUserLibrary(int ch);

    // Coordinate un-projection.
    int vx(int windowX) const;
    int vy(int windowY) const;

    // Top-bar hit targets (virtual rects filled during paint).
    struct Hit { int x, y, w, h; int action; int arg; };
    std::vector<Hit> hits_;
    void addHit(int x, int y, int w, int h, int action, int arg);
    void handleHit(int action, int arg);
    void writeDragToSession(int kind, int slot, float v);
    float getParamNorm(int kind, int slot) const;
    void applyParamNorm(int kind, int slot, float v);
    void resetParamDefault(int kind, int slot);
    int discreteChoiceCount(int kind, int slot) const;
    void gridDims(int& outCols, int& outRows) const;
    void focusedSlot(int& outKind, int& outAbsSlot) const;
    void focusedRect(int& ax, int& ay, int& aw, int& ah) const;
    int pageCount() const;   // 3 when the channel module supports the arpeggiator, else 2
    void cyclePage(int dir);
    void drawPresetBrowser();
    void drawVizModal();
    void drawOptModal();
    void drawPalModal();
    void openPresetBrowser();
    void closePresetBrowser();
    void drawIoModal();
    void openIoModal();
    void closeIoModal();
    void refreshIoLists();
    void applyIoSelection();
    void drawMapModal();
    void openMapModal() { mapModal_ = true; mapIndex_ = 0; mapLearn_ = false; repaint(); }
    void closeMapModal() { mapModal_ = false; mapLearn_ = false; repaint(); }
    void refreshPresetList();
    void loadPresetAt(int index);
    void savePresetNamed();
    void deletePresetAt(int index);

    // Project browser / performance mode (implemented in ExpanderEditorPerf.cpp).
    void refreshProjectList();
    void openProjectBrowser(int assignPerfSlot = -1);
    void closeProjectBrowser();
    void loadProjectAt(int index);
    void saveProjectCurrent();
    void saveProjectNamed();
    void deleteProjectAt(int index);
    void newProjectInit();
    void drawProjectBrowser();

    void loadPerfSet(const std::string& name);
    void savePerfSet();
    void preloadPerformanceSet();
    void queuePerfSlot(int slot);
    void launchPerfSlot(int slot);
    void captureCurToPerfSlot(int slot);
    void stepPerformanceClock();
    void drawPerformanceView();
    void drawSequencerView();
    void syncSeqOctaveForTrack(int ch);
    void refreshPerfSetList();
    void openPerfSetBrowser();
    void closePerfSetBrowser();
    void loadPerfSetAt(int index);
    void savePerfSetNamed();
    void deletePerfSetAt(int index);
    void drawPerfSetBrowser();
    void drawPerfHelpModal();


    // Strata user wavetable browser modal.
    void openStrataUserModal();
    void closeStrataUserModal();
    void refreshStrataUserFiles();
    void loadStrataUserPreview(int fileIndex);
    void drawStrataUserModal();

    // FX tab sub-pages.
    void drawFxStrip();
    void drawFxInsert();
    void drawFxSend();
    void drawFxComp();

    AudioEngine& engine_;
    Session& session_;
    MidiRingBuffer& midi_;
    AudioBackend& audio_;
    MidiInputRouter& midiIn_;
    SessionRecorder& recorder_;
    PixelVisualizer viz_;

    std::vector<bool> fb_;
    juce::Image img_;  // pre-allocated 480x456 RGB, reused every frame
    int scale_ = 2;
    int destW_ = 960, destH_ = 912;  // largest centered rect matching kVW:kVH
    int ox_ = 0, oy_ = 0;

    // Recorder strip UI state.
    int recTick_ = 0;            // 30Hz tick counter for blink
    bool wasRecording_ = false;  // previous isRecording() for edge detect
    int recFeedback_ = 0;        // countdown (ticks) for "SAVED ..." feedback

    // UI state
    int selectedChannel_ = 0;
    int page_ = 0;
    int masterPage_ = 0;  // MASTER tab: 0 = delay/reverb/comp, 1 = sidechain/comp
    int selectedTrack_ = 0;
    int midiRx_ = 0;  // 0 = omni
    bool usbSend_ = true;
    int tab_ = 0;     // 0 TRACKS, 1 SYNTH, 2 ARP, 3 LFO, 4 FX
    int fxPage_ = 0;  // FX tab sub-page: 0 STRIP, 1 INSERT, 2 SEND, 3 COMP
    int seqPage_ = 0;
    int seqOctave_ = 4;
    int seqSelectedStep_ = -1;
    int seqSelectedPitch_ = -1;
    int seqSelectedNoteIdx_ = -1;
    uint8_t seqDefaultLen_ = 1;
    uint8_t seqDefaultVel_ = 85;
    bool seqDefaultAcc_ = false;
    bool seqDefaultSld_ = false;
    std::array<int, kNumChannels> seqOctavePerTrack_{{4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4}};
    int seqCursorStep_ = 0;
    int seqCursorPitch_ = 60;
    int seqAuditionPitch_ = -1;
    int seqAuditionTicks_ = 0;
    bool ccFocusScreen_ = true;  // CC:SCRN (true) vs CC:SYNT (false)
    bool flw_ = false;           // FLW auto-follow channel (default OFF)
    bool help_ = false;          // keybind legend overlay
    int lastFlwChannel_ = -1;
    int tracksFocus_ = 0;        // highlighted tile in TRACKS grid
    int focusLevel_ = 0;         // 0 = tab bar, 1 = page grid
    int gridRow_ = 0;            // grid cursor row (SYNTH/TRK/MASTER)
    int gridCol_ = 0;            // grid cursor col

    int dragParam_ = -1;
    int dragKind_ = 0;  // 0 none, 1 param, 2 fx, 3 master, 4 lfo
    int dragStartX_ = 0, dragStartY_ = 0, dragLastX_ = 0, dragLastY_ = 0;
    float dragVal_ = 0.0f;
    bool dragMoved_ = false;

    // Track hotkeys (1-8, double-tap = upper bank 9-16).
    int trackBank_ = 0;
    int lastHotkey_ = -1;
    int hotkeyCountdown_ = 0;
    // Auto-switch SYNTH page when a Page A/B CC lands on the shown channel.
    unsigned int lastSynthCcSeq_ = 0;
    unsigned int lastMasterCcSeq_ = 0;
    unsigned int lastArpCcSeq_ = 0;
    unsigned int lastTrackCcSeq_ = 0;

    // Reactive MIDI CC highlight: per-slot activity flash, set to 1.0f by
    // timerCallback() when the matching engine CC sequence advances for the
    // viewed channel/track, decayed *= 0.72f per 30 Hz tick (0 below 0.04f).
    // UI thread only. Fixed-size arrays: no allocation in paint/timer paths.
    float ccFlashSynth_[16]{};
    float ccFlashArp_[8]{};
    float ccFlashLfo_[24]{};
    float ccFlashTrk_[8]{};
    float ccFlashMaster_[16]{};

    // Per-channel TRACKS "NOTE" flash (independent across channels).
    uint32_t lastChNote_[16]{};
    float chNoteFlash_[16]{};

    // [VIZ] browser modal.
    bool vizModal_ = false;
    int vizCursor_ = 0;

    // [OPT] options modal + LFO tab.
    bool optModal_ = false;
    bool palModal_ = false;
    int draggingPalSlider_ = -1;
    bool draggingStrata3D_ = false;
    int editingHexTarget_ = 0; // 0 none, 1 BG, 2 FG
    std::shared_ptr<juce::FileChooser> activeFileChooser_;
    int optCursor_ = 0;
    int lfoPage_ = 0;
    uint32_t lastLfoCcSeq_ = 0;

    // Pickup-blocked feedback.
    uint32_t lastPickupBlocked_ = 0;
    int pkpWait_ = 0;
    uint32_t lastLfoLockBlocked_ = 0;
    int lfoLockToast_ = 0;

    // Preset browser overlay.
    bool presetBrowser_ = false;
    int presetMode_ = 0;  // 0 = browse, 1 = save-name entry
    std::vector<std::string> presetList_;
    int presetIndex_ = 0;
    juce::String presetName_;

    // Project browser overlay.
    bool projectBrowser_ = false;
    int projectMode_ = 0;  // 0 browse, 1 save-name entry
    std::vector<std::string> projectList_;
    int projectIndex_ = 0;
    juce::String projectName_;
    int projectAssignPerfSlot_ = -1;

    // Performance mode.
    bool perfMode_ = false;
    bool perfRunning_ = false;
    PerformanceSet perfSet_;
    std::vector<Session> perfPreloaded_{16};
    std::array<bool, 16> perfHasPreload_{};
    int perfCursor_ = 0;
    int perfActiveSlot_ = -1;
    std::vector<int> perfQueue_;
    double perfTotalBeats_ = 0.0;
    double perfSlotStartBeat_ = 0.0;
    double perfTargetLaunchBeat_ = 0.0;
    int64_t perfLastClockTicks_ = -1;
    double perfLastTimerSec_ = 0.0;
    uint32_t perfLastClockResetSeq_ = 0;
    uint32_t perfLastPcSeq_ = 0;
    bool perfSetBrowser_ = false;
    int perfSetMode_ = 0;
    std::vector<std::string> perfSetList_;
    int perfSetIndex_ = 0;
    juce::String perfSetName_;
    bool perfHelpModal_ = false;

    // [I/O] device picker modal.
    bool ioModal_ = false;
    int ioSection_ = 0;  // 0 = AUDIO, 1 = MIDI
    std::vector<std::string> ioAudio_;
    std::vector<std::pair<juce::String, juce::String>> ioMidi_;  // {name, identifier}
    int ioIndex_ = 0;

    // [MAP] custom CC map / MIDI learn modal.
    bool mapModal_ = false;
    int mapIndex_ = 0;
    bool mapLearn_ = false;
    int lastSeenCc_ = -1;
    unsigned int lastPageFlip_ = 0;

    // [USER WAVETABLE] Strata user wavetable browser modal.
    bool strataUserModal_ = false;
    bool bpmEditing_ = false; juce::String bpmInput_;
    std::string strataUserCurrentDir_;  // current folder being browsed (resets to session_.wavetablesDir on open)
    int strataUserCursor_ = 0;
    int strataUserScroll_ = 0;
    bool strataUserHasParent_ = false;  // true when a ".." parent entry is present in strataUserFiles_[0]
    int strataUserAuditionTicks_ = 0;  // 30Hz countdown for auto note-off (21 ticks = ~0.7 s)
    std::vector<std::string> strataUserFiles_;   // full paths of entries in current dir
    std::vector<char> strataUserIsDir_;          // parallel flag: true = directory, false = .wav file
    std::string strataUserPreview_;
    int strataUserPreviewFrames_ = 0;
    std::vector<float> strataUserPreviewData_;  // flattened 64*256 preview for the highlighted file

    unsigned int lastNoteOn_ = 0;
    unsigned int lastCc_ = 0;
    float noteFlash_ = 0.0f;
    float strataAudioEnv_ = 0.0f;

    enum HitAction {
        H_NONE = 0, H_CH, H_RX, H_MODULE, H_PAGE, H_USB, H_TAB, H_TRACK,
        H_PARAM, H_FX, H_MASTER, H_CCBANK, H_CCFOCUS, H_FLW, H_HELP, H_TRACKSELECT,
        H_MASTERPAGE, H_PRS, H_PRSLOAD, H_PRSSAVE, H_PRSDEL, H_IO, H_IOLOAD, H_PAL, H_MODAL_BG, H_DEVICE, H_MAP,
        H_PP, H_DLYTYPE, H_REVTYPE, H_TRKFXTYPE, H_MASTERSND, H_REC, H_VIZ_MODE, H_VIZ_AUTO, H_VIZ_STAGE,
        H_VIZ_BROWSE, H_VIZ_PREV, H_VIZ_NEXT, H_VIZ_Q, H_VIZ_SELECT, H_VIZ_Q_TOGGLE,
        H_VIZ_ALL, H_VIZ_NONE, H_VIZ_CLOSE, H_VIZ_INT, H_PKP, H_OPT, H_LFO, H_STRATA_3D,
        H_CFG,
        H_STRATA_USER_OPEN, H_STRATA_USER_LOAD, H_STRATA_USER_CLOSE, H_STRATA_USER_DIR,
        H_STRATA_USER_LIST, H_STRATA_USER_AUDITION,
        H_POPUP, H_POPUPITEM,
        H_FX_PAGE, H_FX_INS_TYPE, H_FX_TRACK, H_FX_BYPASS, H_FX_RESET,
        H_PRJ, H_PRJ_LOAD, H_PRJ_SAVE, H_PRJ_SAVEAS, H_PRJ_NEW, H_PRJ_DEL,
     H_MAP_SLOT, H_PERF_CLR_Q,
        H_PERF, H_PERF_PAD, H_PERF_RUN, H_PERF_QUANT, H_PERF_PC,
        H_PERF_CAP, H_PERF_ASSIGN, H_PERF_CLR, H_PERF_FOLLOW, H_PERF_LEN,
        H_PERF_SET_OPEN, H_PERF_SET_SAVE, H_PERF_SET_LOAD, H_PERF_SET_NEW, H_PERF_SET_SAVEAS, H_PERF_SET_DEL,
     H_PERF_HELP,
     H_SEQ_TRK, H_SEQ_PAGE, H_SEQ_LEN, H_SEQ_OCT_UP, H_SEQ_OCT_DN, H_SEQ_PLAY, H_SEQ_CLEAR, H_SEQ_DUPL, H_SEQ_CELL, H_SEQ_KEY, H_SEQ_LEN_DEC, H_SEQ_LEN_INC, H_SEQ_VEL_DEC, H_SEQ_VEL_INC, H_SEQ_DEL_NOTE, H_SEQ_PAT_OCT_DN, H_SEQ_PAT_OCT_UP, H_SEQ_NOTE_ACC, H_SEQ_NOTE_SLD,
     H_BPM, H_TRK_MUTE, H_TRK_SOLO
    };

    // UI tab (0 TRACKS,1 SYNTH,2 ARP,3 LFO,4 FX) -> engine activeTab
    // (0 SYNTH,1 ARP,2 TRK FX,3 MASTER,4 LFO).
    int uiTabToEngineTab(int uiTab) const {
        switch (uiTab) {
            case 0: return 0;  // TRACKS -> SYNTH
            case 1: return 0;  // SYNTH
            case 2: return 1;  // ARP
            case 3: return 4;  // LFO
            case 4: return fxPage_ == 0 ? 2 : fxPage_ == 1 ? 5 : 3;  // FX: STRIP->2, INSERT->5, SEND/COMP->3
            case 5: return 0;  // SEQ (engine uses channel synth)
            default: return 0;
        }
    }
};

}  // namespace expander