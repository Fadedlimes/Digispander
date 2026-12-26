#include "ExpanderEditor.h"
#include "ExpanderEditorInternal.h"

#include "ModuleRegistry.h"
#include "MidiInputRouter.h"
#include "TrackInsert.h"
#include "ParameterMap.h"
#include "Delay.h"
#include "strata/StrataModule.h"
#include "granular/GranularModule.h"
#include "MidiClock.h"
#include "SessionRecorder.h"
#include "PopupLayout.h"
#include "viz/VizRegistry.h"

#include <filesystem>

using namespace expander::detail;

namespace expander {

void ExpanderEditor::handleHit(int action, int arg) {
    switch (action) {
        case H_CH: selectedChannel_ = arg; selectedTrack_ = arg; engine_.setFocusTrack(selectedTrack_); lastFlwChannel_ = -1; syncSeqOctaveForTrack(selectedChannel_); break;
        case H_RX: midiRx_ = (midiRx_ + 1) % 17; engine_.setMidiRx(midiRx_); break;  // 0..16
        case H_TAB: perfMode_ = false; tab_ = arg; engine_.setActiveTab(uiTabToEngineTab(tab_)); break;
        case H_TRACK: selectedTrack_ = arg; engine_.setFocusTrack(selectedTrack_); break;
        case H_TRACKSELECT: selectedChannel_ = arg; selectedTrack_ = arg; engine_.setFocusTrack(selectedTrack_); tracksFocus_ = arg; tab_ = 1; engine_.setActiveTab(0); syncSeqOctaveForTrack(selectedChannel_); break;
        case H_MODULE: {
            auto ids = moduleIds();
            if (ids.empty()) break;
            const Module* m = engine_.module(selectedChannel_);
            int cur = 0;
            for (size_t i = 0; i < ids.size(); ++i)
                if (m && ids[i] == m->id()) { cur = static_cast<int>(i); break; }
            const int next = (cur + 1) % static_cast<int>(ids.size());
            auto mod = createModule(ids[static_cast<size_t>(next)]);
            if (mod) {
                engine_.setModule(selectedChannel_, std::move(mod));
                session_.channelModule[static_cast<size_t>(selectedChannel_)] = ids[static_cast<size_t>(next)];
                // Reset this channel's session params to the new module's INIT
                // defaults (mirrors the freshly seeded paramMirror_).
                for (int i = 0; i < 16; ++i) {
                    const float v = engine_.paramMirror(selectedChannel_, i);
                    session_.channelParam[static_cast<size_t>(selectedChannel_)]
                                      [static_cast<size_t>(i)] = (v < 0.0f) ? 0.5f : v;
                }
                for (int i = 0; i < 8; ++i) {
                    const float v = engine_.configMirror(selectedChannel_, i);
                    session_.channelConfigParam[static_cast<size_t>(selectedChannel_)]
                                              [static_cast<size_t>(i)] = (v < 0.0f) ? 0.5f : v;
                }
                if (page_ >= pageCount()) page_ = pageCount() - 1;
            }
            break;
        }
        case H_PAGE:
            if (tab_ == 3) { lfoPage_ = std::clamp(arg, 0, 2); engine_.setActiveLfoPage(lfoPage_); repaint(); }
            else if (arg >= 0 && arg < pageCount()) { page_ = arg; engine_.setSynthPage(std::min(page_, 1)); repaint(); }
            else cyclePage(1);
            break;
        case H_MASTERPAGE: masterPage_ ^= 1; break;
        case H_PP: session_.delayPingPong = !session_.delayPingPong; engine_.setDelayPingPong(session_.delayPingPong); break;
        case H_DLYTYPE: {
            const int t = (std::clamp(session_.delayType, 0, 2) + 1) % 3;
            session_.delayType = t; engine_.setDelayType(t);
            break;
        }
        case H_REVTYPE: {
            const int t = (std::clamp(session_.reverbType, 0, 2) + 1) % 3;
            session_.reverbType = t; engine_.setReverbType(t);
            break;
        }
        case H_TRKFXTYPE: {
            const int cur = std::clamp(session_.trackFxType[static_cast<size_t>(selectedTrack_)], 0, 2);
            const int t = (cur + 1) % 3;
            session_.trackFxType[static_cast<size_t>(selectedTrack_)] = t;
            engine_.setTrackFxType(selectedTrack_, t);
            break;
        }
        case H_FX_PAGE: {
            fxPage_ = std::clamp(arg, 0, 3);
            engine_.setActiveTab(uiTabToEngineTab(tab_));
            repaint();
            break;
        }
        case H_FX_INS_TYPE: {
            const int cur = std::clamp(engine_.trackInsertType(selectedTrack_), 0, 6);
            const int t = (cur + 1) % 7;
            engine_.setTrackInsertType(selectedTrack_, t);
            session_.trackInsertType[static_cast<size_t>(selectedTrack_)] = t;
            // Reset insert params to the musical defaults of the new type.
            auto specs = TrackInsert::paramSpecs(t);
            for (int i = 0; i < 8; ++i) {
                const double v = valueToNorm(specs[static_cast<size_t>(i)], specs[static_cast<size_t>(i)].def);
                engine_.setTrackInsertParam(selectedTrack_, i, v);
                session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(i)] = v;
            }
            // Sync STRIP INS (slot 4) <-> INSERT MIX (slot 7): MIX default differs
            // per type (0.0 for SAT/CRUSH/FOLD, 0.5 for mod types).
            if (t <= 2) {
                session_.trackDrive[static_cast<size_t>(selectedTrack_)] = 0.0;
            } else {
                session_.trackDrive[static_cast<size_t>(selectedTrack_)] = 0.5;
            }
            repaint();
            break;
        }
        case H_FX_TRACK: {
            // Open a track selector popup listing TRK 1..TRK <activeChannels>.
            tryOpenChoicePopup(7, -1, 110, 322, 72, 14);
            break;
        }
        case H_FX_BYPASS: {
            const bool cur = engine_.trackInsertBypass(selectedTrack_);
            engine_.setTrackInsertBypass(selectedTrack_, !cur);
            session_.trackInsertBypass[static_cast<size_t>(selectedTrack_)] = !cur;
            repaint();
            break;
        }
        case H_FX_RESET: {
            const int insT = engine_.trackInsertType(selectedTrack_);
            auto specs = TrackInsert::paramSpecs(insT);
            for (int i = 0; i < 8; ++i) {
                const double v = valueToNorm(specs[static_cast<size_t>(i)], specs[static_cast<size_t>(i)].def);
                engine_.setTrackInsertParam(selectedTrack_, i, v);
                session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(i)] = v;
            }
            repaint();
            break;
        }
        case H_MASTERSND: {
            const int ch = selectedChannel_;
            const float dly = engine_.trackSendDelay(ch);
            const float rev = engine_.trackSendReverb(ch);
            if (dly <= 0.0f && rev <= 0.0f) {
                // Quick-enable: set sends to 35% on current channel and track
                engine_.setTrackSendDelay(ch, 0.35);
                engine_.setTrackSendReverb(ch, 0.35);
                session_.trackSendDelay[static_cast<size_t>(ch)] = 0.35;
                session_.trackSendReverb[static_cast<size_t>(ch)] = 0.35;
                selectedTrack_ = ch;
                engine_.setFocusTrack(ch);
            } else {
                selectedTrack_ = ch;
                engine_.setFocusTrack(ch);
                tab_ = 4;
                engine_.setActiveTab(uiTabToEngineTab(tab_));
            }
            repaint();
            break;
        }
        case H_PRS: if (presetBrowser_) closePresetBrowser(); else openPresetBrowser(); break;
        case H_PRSLOAD: loadPresetAt(arg); break;
        case H_PRSSAVE: presetMode_ = 1; presetName_ = "PATCH-01"; repaint(); break;
        case H_PRSDEL: deletePresetAt(presetIndex_); break;
        case H_PRJ: openProjectBrowser(); break;
        case H_PRJ_LOAD: loadProjectAt(arg); break;
        case H_PRJ_SAVE: saveProjectCurrent(); break;
        case H_PRJ_SAVEAS: projectMode_ = 1; projectName_ = "PROJ-01"; repaint(); break;
        case H_PRJ_NEW: newProjectInit(); break;
        case H_PRJ_DEL: deleteProjectAt(projectIndex_); break;
        case H_PERF: perfMode_ = !perfMode_; repaint(); break;
        case H_PERF_PAD: perfCursor_ = arg; queuePerfSlot(arg); repaint(); break;
        case H_PERF_RUN: perfRunning_ = !perfRunning_; if (perfRunning_) perfLastTimerSec_ = juce::Time::getMillisecondCounterHiRes() * 0.001; repaint(); break;
        case H_PERF_QUANT: perfSet_.quantize = static_cast<PerfQuantize>((static_cast<int>(perfSet_.quantize) + 1) % 5); savePerfSet(); repaint(); break;
        case H_PERF_PC: perfSet_.midiProgramChange = !perfSet_.midiProgramChange; savePerfSet(); repaint(); break;
        case H_PERF_CAP: captureCurToPerfSlot(perfCursor_); repaint(); break;
        case H_PERF_ASSIGN: openProjectBrowser(perfCursor_); break;
        case H_PERF_CLR: perfSet_.slots[static_cast<size_t>(perfCursor_)].projectName.clear(); if (perfActiveSlot_ == perfCursor_) perfActiveSlot_ = -1; perfQueue_.erase(std::remove(perfQueue_.begin(), perfQueue_.end(), perfCursor_), perfQueue_.end()); preloadPerformanceSet(); savePerfSet(); repaint(); break;
        case H_PERF_CLR_Q: perfQueue_.clear(); repaint(); break;
        case H_PERF_FOLLOW: { int f = static_cast<int>(perfSet_.slots[static_cast<size_t>(perfCursor_)].follow); f = (f + 1) % 3; perfSet_.slots[static_cast<size_t>(perfCursor_)].follow = static_cast<PerfFollowAction>(f); savePerfSet(); repaint(); break; }
        case H_PERF_LEN: tryOpenChoicePopup(8, -1, 100, 313, 72, 15); break;
        case H_PERF_SET_OPEN: openPerfSetBrowser(); break;
        case H_PERF_SET_SAVE: savePerfSet(); repaint(); break;
        case H_PERF_SET_LOAD: loadPerfSetAt(arg); break;
        case H_PERF_SET_NEW: perfSetMode_ = 1; perfSetName_ = "PERF-01"; repaint(); break;
        case H_PERF_SET_SAVEAS: perfSetMode_ = 1; perfSetName_ = "PERF-01"; repaint(); break;
        case H_PERF_SET_DEL: deletePerfSetAt(perfSetIndex_); break;
        case H_PERF_HELP: perfHelpModal_ = !perfHelpModal_; repaint(); break;
        case H_IO: if (ioModal_) closeIoModal(); else openIoModal(); break;
        case H_IOLOAD: ioIndex_ = arg; applyIoSelection(); break;
        case H_PAL:
            if (arg == -1) { palModal_ = false; }
            else if (arg == -4) { // swap
                std::swap(session_.customBg, session_.customFg);
            } else if (arg == -2) { // preset prev
                session_.palette = (session_.palette + 15) % 17;
            } else if (arg == -3) { // preset next
                session_.palette = (session_.palette + 1) % 17;
            } else {
                palModal_ = !palModal_;
            }
            repaint();
            break;
        case H_DEVICE: {
            int m = static_cast<int>(session_.profile.mode);
            m = (m + 1) % 5;
            session_.profile = DeviceProfile::forMode(static_cast<DeviceMode>(m));
            engine_.setProfile(session_.profile);
            break;
        }
        case H_MAP: if (mapModal_) closeMapModal(); else openMapModal(); break;
        case H_MAP_SLOT: if (mapIndex_ == arg) mapLearn_ = !mapLearn_; else { mapIndex_ = arg; mapLearn_ = true; } repaint(); break;
        case H_USB: usbSend_ = !usbSend_; engine_.setUsbSend(usbSend_); session_.usbSend = usbSend_; break;
        case H_CCBANK: {
            session_.ccBank ^= 1;
            engine_.setCcBank(session_.ccBank);
            break;
        }
        case H_CCFOCUS: ccFocusScreen_ = !ccFocusScreen_; engine_.setCcFocus(ccFocusScreen_ ? 1 : 0); session_.ccFocus = ccFocusScreen_; break;
        case H_PKP: engine_.setCcPickup(!engine_.ccPickup()); session_.ccPickup = engine_.ccPickup(); break;
        case H_OPT:
            if (arg >= 0) {
                if (arg == 6) { // REC DIR async
                    activeFileChooser_ = std::make_shared<juce::FileChooser>("Select Recordings Directory", juce::File(), "*");
                    juce::Component::SafePointer<ExpanderEditor> safe(this);
                    activeFileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc) {
                        if (safe == nullptr) return;
                        auto res = fc.getResult();
                        if (res != juce::File()) safe->session_.recordingsDir = res.getFullPathName().toStdString();
                        safe->repaint();
                    });
                    return;
                }
                if (arg == 7) { // WT DIR async
                    activeFileChooser_ = std::make_shared<juce::FileChooser>("Select Wavetables Directory", juce::File(), "*");
                    juce::Component::SafePointer<ExpanderEditor> safe(this);
                    activeFileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc) {
                        if (safe == nullptr) return;
                        auto res = fc.getResult();
                        if (res != juce::File()) safe->session_.wavetablesDir = res.getFullPathName().toStdString();
                        safe->repaint();
                    });
                    return;
                }
                if (arg == 8) { optModal_ = false; palModal_ = true; repaint(); return; }
                if (arg == 106) { session_.recordingsDir.clear(); repaint(); return; }
                if (arg == 107) { session_.wavetablesDir.clear(); repaint(); return; }
                switch (arg) {
                    case 0: engine_.setLfoCcLock(!engine_.lfoCcLock()); session_.lfoCcLock = engine_.lfoCcLock(); break;
                    case 1: engine_.setCcPickup(!engine_.ccPickup()); session_.ccPickup = engine_.ccPickup(); break;
                    case 2: ccFocusScreen_ = !ccFocusScreen_; engine_.setCcFocus(ccFocusScreen_ ? 1 : 0); session_.ccFocus = ccFocusScreen_; break;
                    case 3: session_.ccBank ^= 1; engine_.setCcBank(session_.ccBank); break;
                    case 4: usbSend_ = !usbSend_; engine_.setUsbSend(usbSend_); session_.usbSend = usbSend_; break;
                    case 5: flw_ = !flw_; break;
                }
            } else { optModal_ = !optModal_; optCursor_ = 0; }
            break;
        case H_LFO: break;  // handled by drag (dragKind 4)
        case H_FLW: flw_ = !flw_; break;
        case H_HELP: help_ = !help_; break;
        case H_REC:
            if (recorder_.isRecording()) recorder_.stop();
            else { recorder_.setRecordingsDir(session_.recordingsDir.empty() ? juce::File() : juce::File(juce::String(session_.recordingsDir))); recorder_.start(); }
            break;
        case H_VIZ_MODE: viz_.setMode(static_cast<VizMode>(arg)); break;
        case H_VIZ_AUTO: viz_.setAutoCycle(!viz_.autoCycle()); break;
        case H_VIZ_STAGE:
            if (viz_.activeId() == "off") viz_.setActiveId("gol");
            viz_.triggerBurst();
            break;
        case H_VIZ_BROWSE:
            vizModal_ = !vizModal_;
            vizCursor_ = VizRegistry::instance().indexOfId(viz_.activeId());
            if (vizCursor_ < 0) vizCursor_ = 0;
            break;
        case H_VIZ_PREV: viz_.cycleMode(-1); session_.vizId = viz_.activeId(); break;
        case H_VIZ_NEXT: viz_.cycleMode(1); session_.vizId = viz_.activeId(); break;
        case H_VIZ_Q:
            viz_.setAutoCycle(!viz_.autoCycle());
            session_.vizAutoQueue = viz_.autoCycle();
            break;
        case H_VIZ_SELECT:
            viz_.setActiveId(VizRegistry::instance().entry(arg).id);
            session_.vizId = viz_.activeId();
            break;
        case H_VIZ_Q_TOGGLE:
            viz_.toggleInQueue(VizRegistry::instance().entry(arg).id);
            session_.vizQueue = viz_.queueIds();
            break;
        case H_VIZ_ALL: {
            std::vector<std::string> all;
            const int n = VizRegistry::instance().count();
            for (int i = 0; i < n; ++i) all.push_back(VizRegistry::instance().entry(i).id);
            viz_.setQueueIds(all);
            session_.vizQueue = all;
            break;
        }
        case H_VIZ_NONE:
            viz_.setQueueIds({});
            session_.vizQueue = {};
            break;
        case H_VIZ_CLOSE: vizModal_ = false; break;
        case H_STRATA_USER_OPEN: openStrataUserModal(); break;
        case H_STRATA_USER_CLOSE: closeStrataUserModal(); break;
        case H_STRATA_USER_LIST: {
            namespace fs = std::filesystem;
            if (strataUserIsDir_[static_cast<size_t>(arg)]) {
                // Navigate into subdirectory (or parent if "..").
                fs::path curDir = strataUserCurrentDir_.empty() ? session_.wavetablesDir : strataUserCurrentDir_;
                fs::path newDir = curDir / strataUserFiles_[static_cast<size_t>(arg)];
                fs::path basePath(session_.wavetablesDir);
                // Check if this is the ".." parent entry.
                bool isParent = false;
                try {
                    auto rel = fs::relative(newDir, basePath);
                    if (rel.string() == "..") isParent = true;
                } catch (...) { isParent = false; }
                if (isParent) {
                    // Go up one level from current dir.
                    strataUserCurrentDir_ = curDir.parent_path().string();
                    // If we've gone above the base, reset to base.
                    try {
                        auto rel2 = fs::relative(fs::path(strataUserCurrentDir_), basePath);
                        if (rel2.string().find("..") != std::string::npos) strataUserCurrentDir_ = basePath.string();
                    } catch (...) { strataUserCurrentDir_ = basePath.string(); }
                } else {
                    strataUserCurrentDir_ = newDir.string();
                }
                strataUserCursor_ = 0;
                strataUserScroll_ = 0;
                refreshStrataUserFiles();
            } else {
                strataUserCursor_ = arg;
                loadStrataUserPreview(arg);
            }
            repaint();
            break;
        }
        case H_STRATA_USER_DIR: {
            activeFileChooser_ = std::make_shared<juce::FileChooser>("Select Wavetables Directory", juce::File(), "*");
            juce::Component::SafePointer<ExpanderEditor> safe(this);
            activeFileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc) {
                if (safe == nullptr) return;
                auto res = fc.getResult();
                if (res != juce::File()) { safe->session_.wavetablesDir = res.getFullPathName().toStdString(); safe->refreshStrataUserFiles(); }
                safe->repaint();
            });
            break;
        }
        case H_STRATA_USER_AUDITION: {
            if (strataUserCursor_ >= 0 && strataUserCursor_ < static_cast<int>(strataUserFiles_.size()) && strataUserIsDir_[static_cast<size_t>(strataUserCursor_)] == 0) {
                const std::string& path = strataUserFiles_[static_cast<size_t>(strataUserCursor_)];
                Module* m = engine_.module(selectedChannel_);
                auto* sm = dynamic_cast<StrataModule*>(m);
                if (sm) {
                    sm->setLibrary(strata::makeLibraryWithUserFile(path));
                    int N = static_cast<int>(sm->library()->banks.size());
                    const double userNorm = (N - 1 + 0.5) / static_cast<double>(N);
                    engine_.setChannelParam(selectedChannel_, 0, userNorm);
                    engine_.setParamMirror(selectedChannel_, 0, static_cast<float>(userNorm));
                    session_.channelParam[static_cast<size_t>(selectedChannel_)][0] = userNorm;
                }
                engine_.auditionNote(selectedChannel_, 60, 100, true);
                strataUserAuditionTicks_ = 21;  // ~0.7 s at 30 Hz
            }
            repaint();
            break;
        }
        case H_STRATA_USER_LOAD: {
            if (strataUserCursor_ >= 0 && strataUserCursor_ < static_cast<int>(strataUserFiles_.size()) && strataUserIsDir_[static_cast<size_t>(strataUserCursor_)] == 0) {
                session_.strataUserWav = strataUserFiles_[static_cast<size_t>(strataUserCursor_)];
                installStrataUserLibrary(selectedChannel_);
                Module* m = engine_.module(selectedChannel_);
                auto* sm = dynamic_cast<StrataModule*>(m);
                if (sm) {
                    int N = static_cast<int>(sm->library()->banks.size());
                    const double userNorm = (N - 1 + 0.5) / static_cast<double>(N);
                    engine_.setChannelParam(selectedChannel_, 0, userNorm);
                    engine_.setParamMirror(selectedChannel_, 0, static_cast<float>(userNorm));
                    session_.channelParam[static_cast<size_t>(selectedChannel_)][0] = userNorm;
                }
            }
            closeStrataUserModal();
            break;
        }
        case H_VIZ_INT: {
            const int opts[4] = {10, 15, 30, 60};
            int cur = viz_.cycleIntervalSec(), idx = 0;
            for (int i = 0; i < 4; ++i) if (opts[i] == cur) idx = i;
            viz_.setCycleIntervalSec(opts[(idx + 1) % 4]);
            session_.vizIntervalSec = viz_.cycleIntervalSec();
            break;
        }
        case H_SEQ_TRK: selectedChannel_ = (selectedChannel_ + 1) % std::max(1, session_.profile.activeChannels); selectedTrack_ = selectedChannel_; engine_.setFocusTrack(selectedTrack_); syncSeqOctaveForTrack(selectedChannel_); repaint(); break;
        case H_SEQ_PAGE: seqPage_ = std::clamp(arg, 0, 3); repaint(); break;
        case H_SEQ_LEN: {
            auto& pat = engine_.trackPattern(selectedChannel_);
            int ns = pat.numSteps;
            if (ns == 16) ns = 32; else if (ns == 32) ns = 48; else if (ns == 48) ns = 64; else ns = 16;
            pat.numSteps = ns;
            session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
            engine_.setTrackPattern(selectedChannel_, pat);
            repaint(); break;
        }
        case H_SEQ_OCT_UP: if (seqOctave_ < 9) ++seqOctave_; seqOctavePerTrack_[static_cast<size_t>(selectedChannel_)] = seqOctave_; repaint(); break;
        case H_SEQ_OCT_DN: if (seqOctave_ > 0) --seqOctave_; seqOctavePerTrack_[static_cast<size_t>(selectedChannel_)] = seqOctave_; repaint(); break;
        case H_SEQ_PLAY: engine_.setSequencerPlaying(!engine_.isSequencerPlaying()); repaint(); break;
        case H_SEQ_CLEAR: {
            auto& pat = engine_.trackPattern(selectedChannel_);
            pat.clear();
            session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
            engine_.setTrackPattern(selectedChannel_, pat);
            seqSelectedStep_ = -1; seqSelectedPitch_ = -1; seqSelectedNoteIdx_ = -1;
            repaint(); break;
        }
        case H_SEQ_DUPL: {
            auto& pat = engine_.trackPattern(selectedChannel_);
            std::vector<SeqNote> toAdd;
            for (const auto& n : pat.notes) if (n.active && n.step < 16) { SeqNote m = n; m.step = static_cast<uint8_t>(n.step + 16); toAdd.push_back(m); }
            for (const auto& m : toAdd) pat.addNote(m.step, m.note, m.length, m.velocity);
            if (pat.numSteps < 32) pat.numSteps = 32;
            session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
            engine_.setTrackPattern(selectedChannel_, pat);
            repaint(); break;
        }
        case H_SEQ_KEY: {
            if (seqAuditionPitch_ >= 0) engine_.auditionNote(selectedChannel_, seqAuditionPitch_, 0, false);
            engine_.auditionNote(selectedChannel_, arg, 100, true);
            seqAuditionPitch_ = arg;
            seqAuditionTicks_ = 12;
            seqCursorPitch_ = arg;
            repaint(); break;
        }
        case H_SEQ_CELL: {
            int step = (arg >> 8) & 0xFF;
            int pitch = arg & 0xFF;
            seqCursorStep_ = step;
            seqCursorPitch_ = pitch;
            auto& pat = engine_.trackPattern(selectedChannel_);
            bool exists = false;
            int foundIdx = -1;
            int foundStep = step;
            for (int i = 0; i < kMaxSeqNotes; ++i) {
                auto& n = pat.notes[static_cast<size_t>(i)];
                if (n.active && n.note == pitch && step >= n.step && step < n.step + n.length) { exists = true; foundIdx = i; foundStep = n.step; break; }
            }
            if (exists) {
                if (seqSelectedStep_ != foundStep || seqSelectedPitch_ != pitch) {
                    seqSelectedStep_ = foundStep;
                    seqSelectedPitch_ = pitch;
                    seqSelectedNoteIdx_ = foundIdx;
                } else {
                    pat.removeNote(static_cast<uint8_t>(foundStep), static_cast<uint8_t>(pitch));
                    seqSelectedStep_ = -1; seqSelectedPitch_ = -1; seqSelectedNoteIdx_ = -1;
                }
            } else {
                pat.addNote(static_cast<uint8_t>(step), static_cast<uint8_t>(pitch), seqDefaultLen_, seqDefaultVel_, seqDefaultAcc_, seqDefaultSld_);
                seqSelectedStep_ = step; seqSelectedPitch_ = pitch;
                seqSelectedNoteIdx_ = -1;
                for (int i = 0; i < kMaxSeqNotes; ++i) if (pat.notes[static_cast<size_t>(i)].active && pat.notes[static_cast<size_t>(i)].step == step && pat.notes[static_cast<size_t>(i)].note == pitch) { seqSelectedNoteIdx_ = i; break; }
                if (seqAuditionPitch_ >= 0) engine_.auditionNote(selectedChannel_, seqAuditionPitch_, 0, false);
                engine_.auditionNote(selectedChannel_, pitch, 100, true);
                seqAuditionPitch_ = pitch;
                seqAuditionTicks_ = 6;
            }
            session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
            engine_.setTrackPattern(selectedChannel_, pat);
            repaint(); break;
        }
        case H_SEQ_LEN_INC: {
            if (seqSelectedNoteIdx_ >= 0) {
                auto& pat = engine_.trackPattern(selectedChannel_);
                if (seqSelectedNoteIdx_ < kMaxSeqNotes && pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].active) {
                    int l = pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].length;
                    int curStep = pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].step;
                    int maxL = std::min(64, pat.numSteps - curStep);
                    // do not pass next active note on same pitch
                    for (const auto& n : pat.notes) {
                        if (n.active && n.note == pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].note && n.step > curStep && curStep + l + 1 > n.step) {
                            maxL = std::min(maxL, n.step - curStep);
                        }
                    }
                    if (l < maxL) ++l;
                    if (l > maxL) l = maxL;
                    if (l < 1) l = 1;
                    pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].length = static_cast<uint8_t>(l);
                    session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
                    engine_.setTrackPattern(selectedChannel_, pat);
                }
            }
            repaint(); break;
        }
        case H_SEQ_LEN_DEC: {
            if (seqSelectedNoteIdx_ >= 0) {
                auto& pat = engine_.trackPattern(selectedChannel_);
                if (seqSelectedNoteIdx_ < kMaxSeqNotes && pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].active) {
                    int l = pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].length;
                    if (l > 1) --l;
                    pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].length = static_cast<uint8_t>(l);
                    session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
                    engine_.setTrackPattern(selectedChannel_, pat);
                }
            }
            repaint(); break;
        }
        case H_SEQ_VEL_INC: {
            if (seqSelectedNoteIdx_ >= 0) {
                auto& pat = engine_.trackPattern(selectedChannel_);
                if (seqSelectedNoteIdx_ < kMaxSeqNotes && pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].active) {
                    int v = pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].velocity;
                    v = std::min(127, v + 10);
                    pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].velocity = static_cast<uint8_t>(v);
                    session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
                    engine_.setTrackPattern(selectedChannel_, pat);
                }
            }
            repaint(); break;
        }
        case H_SEQ_VEL_DEC: {
            if (seqSelectedNoteIdx_ >= 0) {
                auto& pat = engine_.trackPattern(selectedChannel_);
                if (seqSelectedNoteIdx_ < kMaxSeqNotes && pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].active) {
                    int v = pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].velocity;
                    v = std::max(1, v - 10);
                    pat.notes[static_cast<size_t>(seqSelectedNoteIdx_)].velocity = static_cast<uint8_t>(v);
                    session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
                    engine_.setTrackPattern(selectedChannel_, pat);
                }
            }
            repaint(); break;
        }
        case H_SEQ_DEL_NOTE: {
            if (seqSelectedStep_ >= 0 && seqSelectedPitch_ >= 0) {
                auto& pat = engine_.trackPattern(selectedChannel_);
                pat.removeNote(static_cast<uint8_t>(seqSelectedStep_), static_cast<uint8_t>(seqSelectedPitch_));
                session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
                engine_.setTrackPattern(selectedChannel_, pat);
            }
            seqSelectedStep_ = -1; seqSelectedPitch_ = -1; seqSelectedNoteIdx_ = -1;
            repaint(); break;
        }
        case H_SEQ_NOTE_ACC: {
            auto& pat = engine_.trackPattern(selectedChannel_);
            if (seqSelectedStep_ >= 0 && seqSelectedPitch_ >= 0) {
                for (auto& n : pat.notes) {
                    if (n.active && n.step == seqSelectedStep_ && n.note == seqSelectedPitch_) {
                        n.accent = !n.accent;
                        n.velocity = n.accent ? 115 : 85;
                        break;
                    }
                }
            } else {
                seqDefaultAcc_ = !seqDefaultAcc_;
            }
            session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
            engine_.setTrackPattern(selectedChannel_, pat);
            repaint(); break;
        }
        case H_SEQ_NOTE_SLD: {
            auto& pat = engine_.trackPattern(selectedChannel_);
            if (seqSelectedStep_ >= 0 && seqSelectedPitch_ >= 0) {
                for (auto& n : pat.notes) {
                    if (n.active && n.step == seqSelectedStep_ && n.note == seqSelectedPitch_) {
                        n.slide = !n.slide;
                        break;
                    }
                }
            } else {
                seqDefaultSld_ = !seqDefaultSld_;
            }
            session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
            engine_.setTrackPattern(selectedChannel_, pat);
            repaint(); break;
        }
        case H_SEQ_PAT_OCT_DN: {
            auto& pat = engine_.trackPattern(selectedChannel_);
            bool ok = true;
            for (const auto& n : pat.notes) if (n.active) { if (n.note < 12) { ok = false; break; } }
            if (ok) {
                for (auto& n : pat.notes) if (n.active) n.note = static_cast<uint8_t>(n.note - 12);
                if (seqOctave_ > 0) --seqOctave_;
                seqOctavePerTrack_[static_cast<size_t>(selectedChannel_)] = seqOctave_;
                if (seqCursorPitch_ >= 12) seqCursorPitch_ -= 12;
                if (seqSelectedPitch_ >= 12) seqSelectedPitch_ -= 12;
                // auto-frame octave based on lowest active note
                int minPitch = 127;
                bool any = false;
                for (const auto& n : pat.notes) if (n.active) { any = true; if (n.note < minPitch) minPitch = n.note; }
                if (any) seqOctave_ = std::clamp(minPitch / 12, 0, 9);
                session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
                engine_.setTrackPattern(selectedChannel_, pat);
                if (engine_.isSequencerPlaying()) engine_.requestSequencerFlush(selectedChannel_); // setPattern already flushes if needed
            }
            repaint(); break;
        }
        case H_SEQ_PAT_OCT_UP: {
            auto& pat = engine_.trackPattern(selectedChannel_);
            bool ok = true;
            for (const auto& n : pat.notes) if (n.active) { if (n.note > 115) { ok = false; break; } }
            if (ok) {
                for (auto& n : pat.notes) if (n.active) n.note = static_cast<uint8_t>(n.note + 12);
                if (seqOctave_ < 9) ++seqOctave_;
                seqOctavePerTrack_[static_cast<size_t>(selectedChannel_)] = seqOctave_;
                if (seqCursorPitch_ <= 115) seqCursorPitch_ += 12;
                if (seqSelectedPitch_ >= 0 && seqSelectedPitch_ <= 115) seqSelectedPitch_ += 12;
                int minPitch = 127;
                bool any = false;
                for (const auto& n : pat.notes) if (n.active) { any = true; if (n.note < minPitch) minPitch = n.note; }
                if (any) seqOctave_ = std::clamp(minPitch / 12, 0, 9);
                session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
                engine_.setTrackPattern(selectedChannel_, pat);
            }
            repaint(); break;
        }
        case H_TRK_MUTE: session_.trackUserMute[arg] = !session_.trackUserMute[arg]; engine_.setTrackUserMute(arg, session_.trackUserMute[arg]); repaint(); break;
        case H_TRK_SOLO: session_.trackUserSolo[arg] = !session_.trackUserSolo[arg]; engine_.setTrackUserSolo(arg, session_.trackUserSolo[arg]); repaint(); break;
        default: break;
    }
    repaint();
}

bool ExpanderEditor::keyPressed(const juce::KeyPress& key) {
    if (bpmEditing_) {
        const int kc = key.getKeyCode();
        if (kc == juce::KeyPress::escapeKey) { bpmEditing_ = false; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey) {
            if (!bpmInput_.isEmpty()) {
                double b = std::clamp(bpmInput_.getDoubleValue(), 20.0, 400.0);
                session_.delayBpm = b;
                engine_.setDelayTempo(b);
            }
            bpmEditing_ = false; repaint(); return true;
        }
        if (kc == juce::KeyPress::backspaceKey) { bpmInput_ = bpmInput_.dropLastCharacters(1); repaint(); return true; }
        if (kc >= '0' && kc <= '9') {
            if (bpmInput_.length() < 5) bpmInput_ += juce::String::charToString(static_cast<char>(kc));
            repaint(); return true;
        }
        if (kc == '.' && !bpmInput_.contains(".")) {
            if (bpmInput_.length() < 5) bpmInput_ += ".";
            repaint(); return true;
        }
        return true;
    }
    if (palModal_ && editingHexTarget_ != 0) {
        const int kc = key.getKeyCode();
        if (kc == juce::KeyPress::escapeKey) { editingHexTarget_ = 0; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey || kc == juce::KeyPress::spaceKey) {
            editingHexTarget_ = 0; repaint(); return true;
        }
        if (kc == juce::KeyPress::backspaceKey) {
            std::string& s = (editingHexTarget_==1) ? session_.customBg : session_.customFg;
            if (s.size() > 1) s.pop_back();
            repaint(); return true;
        }
        char c = (char)kc;
        if ((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')) {
            std::string& s = (editingHexTarget_==1) ? session_.customBg : session_.customFg;
            if (s.size() < 7) s.push_back(c);
            if (s.size() == 7) { session_.palette = 16; editingHexTarget_ = 0; }
            repaint(); return true;
        }
        return true;
    }
    if (palModal_ && key.getKeyCode() == juce::KeyPress::escapeKey) { palModal_ = false; editingHexTarget_ = 0; repaint(); return true; }
    const int kc = key.getKeyCode();

    if (choicePopup_.open) {
        const int N = choicePopup_.numItems;
        if (kc == juce::KeyPress::escapeKey) { choicePopup_.open = false; repaint(); return true; }
        if (kc == juce::KeyPress::upKey || kc == juce::KeyPress::leftKey) {
            choicePopup_.selectedIdx = (choicePopup_.selectedIdx + N - 1) % N;
            choicePopup_.hoverIdx = choicePopup_.selectedIdx; repaint(); return true;
        }
        if (kc == juce::KeyPress::downKey || kc == juce::KeyPress::rightKey) {
            choicePopup_.selectedIdx = (choicePopup_.selectedIdx + 1) % N;
            choicePopup_.hoverIdx = choicePopup_.selectedIdx; repaint(); return true;
        }
        if (kc == juce::KeyPress::returnKey || kc == ' ') {
            applyChoicePopup(choicePopup_.selectedIdx); return true;
        }
        return true;
    }

    if (optModal_) {
        if (kc == juce::KeyPress::escapeKey) { optModal_ = false; repaint(); return true; }
        if (kc == juce::KeyPress::upKey) { optCursor_ = (optCursor_ + 9) % 10; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { optCursor_ = (optCursor_ + 1) % 10; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey || kc == ' ') {
            const int i = optCursor_;
            switch (i) {
                case 0: engine_.setLfoCcLock(!engine_.lfoCcLock()); session_.lfoCcLock = engine_.lfoCcLock(); break;
                case 1: engine_.setCcPickup(!engine_.ccPickup()); session_.ccPickup = engine_.ccPickup(); break;
                case 2: ccFocusScreen_ = !ccFocusScreen_; engine_.setCcFocus(ccFocusScreen_ ? 1 : 0); session_.ccFocus = ccFocusScreen_; break;
                case 3: session_.ccBank ^= 1; engine_.setCcBank(session_.ccBank); break;
                case 4: usbSend_ = !usbSend_; engine_.setUsbSend(usbSend_); session_.usbSend = usbSend_; break;
                case 5: flw_ = !flw_; break;
                case 6: {
                    activeFileChooser_ = std::make_shared<juce::FileChooser>("Select Recordings Directory", juce::File(), "*");
                    juce::Component::SafePointer<ExpanderEditor> safe(this);
                    activeFileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc) {
                        if (safe == nullptr) return;
                        auto res = fc.getResult();
                        if (res != juce::File()) safe->session_.recordingsDir = res.getFullPathName().toStdString();
                        safe->repaint();
                    });
                    break;
                }
                case 7: {
                    activeFileChooser_ = std::make_shared<juce::FileChooser>("Select Wavetables Directory", juce::File(), "*");
                    juce::Component::SafePointer<ExpanderEditor> safe(this);
                    activeFileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc) {
                        if (safe == nullptr) return;
                        auto res = fc.getResult();
                        if (res != juce::File()) safe->session_.wavetablesDir = res.getFullPathName().toStdString();
                        safe->repaint();
                    });
                    break;
                }
                case 8: optModal_ = false; palModal_ = true; break;
                case 9: optModal_ = false; break;
            }
            repaint();
            return true;
        }
        return true;
    }

    if (vizModal_) {
        auto& reg = VizRegistry::instance();
        const int n = reg.count();
        if (kc == juce::KeyPress::escapeKey) { vizModal_ = false; repaint(); return true; }
        if (kc == juce::KeyPress::upKey) { if (n > 0) vizCursor_ = (vizCursor_ + n - 1) % n; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { if (n > 0) vizCursor_ = (vizCursor_ + 1) % n; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey) {
            if (n > 0) { viz_.setActiveId(reg.entry(vizCursor_).id); session_.vizId = viz_.activeId(); }
            vizModal_ = false; repaint(); return true;
        }
        if (kc == ' ' && n > 0) {
            viz_.toggleInQueue(reg.entry(vizCursor_).id);
            session_.vizQueue = viz_.queueIds();
            repaint(); return true;
        }
        if (kc == 'q' || kc == 'Q') {
            viz_.setAutoCycle(!viz_.autoCycle());
            session_.vizAutoQueue = viz_.autoCycle();
            repaint(); return true;
        }
        if (kc == 't' || kc == 'T') {
            const int opts[4] = {10, 15, 30, 60};
            int cur = viz_.cycleIntervalSec(), idx = 0;
            for (int i = 0; i < 4; ++i) if (opts[i] == cur) idx = i;
            viz_.setCycleIntervalSec(opts[(idx + 1) % 4]);
            session_.vizIntervalSec = viz_.cycleIntervalSec();
            repaint(); return true;
        }
        if (kc == 'a' || kc == 'A' || kc == 'n' || kc == 'N') {
            std::vector<std::string> all;
            if (kc == 'a' || kc == 'A')
                for (int i = 0; i < n; ++i) all.push_back(reg.entry(i).id);
            viz_.setQueueIds(all);
            session_.vizQueue = all;
            repaint(); return true;
        }
        return true;
    }

    if (strataUserModal_) {
        const int nf = static_cast<int>(strataUserFiles_.size());
        const int rows = 20;
        if (kc == juce::KeyPress::escapeKey) { closeStrataUserModal(); return true; }
        if (kc == juce::KeyPress::upKey && nf > 0) {
            strataUserCursor_ = (strataUserCursor_ + nf - 1) % nf;
            if (strataUserCursor_ < strataUserScroll_) strataUserScroll_ = strataUserCursor_;
            if (!strataUserIsDir_[static_cast<size_t>(strataUserCursor_)]) loadStrataUserPreview(strataUserCursor_);
            repaint(); return true;
        }
        if (kc == juce::KeyPress::downKey && nf > 0) {
            strataUserCursor_ = (strataUserCursor_ + 1) % nf;
            if (strataUserCursor_ >= strataUserScroll_ + rows) strataUserScroll_ = strataUserCursor_ - rows + 1;
            if (!strataUserIsDir_[static_cast<size_t>(strataUserCursor_)]) loadStrataUserPreview(strataUserCursor_);
            repaint(); return true;
        }
        if (kc == juce::KeyPress::pageUpKey && nf > 0) {
            strataUserCursor_ = std::max(0, strataUserCursor_ - rows);
            strataUserScroll_ = std::max(0, strataUserCursor_);
            if (!strataUserIsDir_[static_cast<size_t>(strataUserCursor_)]) loadStrataUserPreview(strataUserCursor_);
            repaint(); return true;
        }
        if (kc == juce::KeyPress::pageDownKey && nf > 0) {
            strataUserCursor_ = std::min(nf - 1, strataUserCursor_ + rows);
            strataUserScroll_ = std::max(0, strataUserCursor_ - rows + 1);
            if (!strataUserIsDir_[static_cast<size_t>(strataUserCursor_)]) loadStrataUserPreview(strataUserCursor_);
            repaint(); return true;
        }
        if ((kc == juce::KeyPress::returnKey || kc == ' ') && nf > 0) {
            if (strataUserIsDir_[static_cast<size_t>(strataUserCursor_)]) {
                namespace fs = std::filesystem;
                fs::path curDir = strataUserCurrentDir_.empty() ? session_.wavetablesDir : strataUserCurrentDir_;
                fs::path newDir = curDir / strataUserFiles_[static_cast<size_t>(strataUserCursor_)];
                fs::path basePath(session_.wavetablesDir);
                bool isParent = false;
                try {
                    auto rel = fs::relative(newDir, basePath);
                    if (rel.string() == "..") isParent = true;
                } catch (...) { isParent = false; }
                if (isParent) {
                    strataUserCurrentDir_ = curDir.parent_path().string();
                    try {
                        auto rel2 = fs::relative(fs::path(strataUserCurrentDir_), basePath);
                        if (rel2.string().find("..") != std::string::npos) strataUserCurrentDir_ = basePath.string();
                    } catch (...) { strataUserCurrentDir_ = basePath.string(); }
                } else {
                    strataUserCurrentDir_ = newDir.string();
                }
                strataUserCursor_ = 0;
                strataUserScroll_ = 0;
                refreshStrataUserFiles();
                repaint();
                return true;
            }
            session_.strataUserWav = strataUserFiles_[static_cast<size_t>(strataUserCursor_)];
            installStrataUserLibrary(selectedChannel_);
            Module* m = engine_.module(selectedChannel_);
            auto* sm = dynamic_cast<StrataModule*>(m);
            if (sm) {
                int N = static_cast<int>(sm->library()->banks.size());
                const double userNorm = (N - 1 + 0.5) / static_cast<double>(N);
                engine_.setChannelParam(selectedChannel_, 0, userNorm);
                engine_.setParamMirror(selectedChannel_, 0, static_cast<float>(userNorm));
                session_.channelParam[static_cast<size_t>(selectedChannel_)][0] = userNorm;
            }
            closeStrataUserModal();
            return true;
        }
        if (kc == juce::KeyPress::backspaceKey) {
            namespace fs = std::filesystem;
            fs::path curDir = strataUserCurrentDir_.empty() ? session_.wavetablesDir : strataUserCurrentDir_;
            fs::path basePath(session_.wavetablesDir);
            bool hasParent = false;
            try {
                auto rel = fs::relative(curDir, basePath);
                if (!rel.empty() && rel.string() != ".") hasParent = true;
            } catch (...) { hasParent = false; }
            if (hasParent) {
                strataUserCurrentDir_ = curDir.parent_path().string();
                try {
                    auto rel2 = fs::relative(fs::path(strataUserCurrentDir_), basePath);
                    if (rel2.string().find("..") != std::string::npos) strataUserCurrentDir_ = basePath.string();
                } catch (...) { strataUserCurrentDir_ = basePath.string(); }
                strataUserCursor_ = 0;
                strataUserScroll_ = 0;
                refreshStrataUserFiles();
                repaint();
            }
            return true;
        }
        return true;
    }

    if (mapModal_) {
        if (kc == juce::KeyPress::escapeKey) { closeMapModal(); return true; }
        if (kc == juce::KeyPress::upKey) { mapIndex_ = (mapIndex_ + 15) % 16; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { mapIndex_ = (mapIndex_ + 1) % 16; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey || kc == ' ' || kc == 'l' || kc == 'L') {
            mapLearn_ = !mapLearn_; repaint(); return true;
        }
        return true;
    }

    if (ioModal_) {
        const int n = (ioSection_ == 0) ? static_cast<int>(ioAudio_.size())
                                        : static_cast<int>(ioMidi_.size());
        if (kc == juce::KeyPress::escapeKey) { closeIoModal(); return true; }
        if (kc == juce::KeyPress::leftKey || kc == juce::KeyPress::rightKey || kc == juce::KeyPress::tabKey) {
            ioSection_ = (ioSection_ + 1) % 2; ioIndex_ = 0; repaint(); return true;
        }
        if (kc == juce::KeyPress::upKey) { if (n > 0) ioIndex_ = (ioIndex_ + n - 1) % n; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { if (n > 0) ioIndex_ = (ioIndex_ + 1) % n; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey) { applyIoSelection(); return true; }
        return true;
    }

    if (perfHelpModal_) {
        if (kc == juce::KeyPress::escapeKey || kc == juce::KeyPress::returnKey || kc == ' ') { perfHelpModal_ = false; repaint(); return true; }
        return true;
    }

    if (projectBrowser_) {
        const int pn = static_cast<int>(projectList_.size());
        if (projectMode_ == 1) {
            if (kc == juce::KeyPress::escapeKey) { projectMode_ = 0; repaint(); return true; }
            if (kc == juce::KeyPress::returnKey) { saveProjectNamed(); return true; }
            if (kc == juce::KeyPress::backspaceKey) { projectName_ = projectName_.dropLastCharacters(1); repaint(); return true; }
            if (kc >= 32 && kc < 127) { projectName_ += juce::String::charToString(static_cast<char>(kc)); repaint(); return true; }
            return true;
        }
        if (kc == juce::KeyPress::escapeKey) { closeProjectBrowser(); return true; }
        if (kc == juce::KeyPress::upKey) { if (pn > 0) projectIndex_ = (projectIndex_ + pn - 1) % pn; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { if (pn > 0) projectIndex_ = (projectIndex_ + 1) % pn; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey) { loadProjectAt(projectIndex_); return true; }
        if (kc == 's' || kc == 'S') { saveProjectCurrent(); return true; }
        if (kc == 'n' || kc == 'N') { newProjectInit(); return true; }
        if (kc == juce::KeyPress::deleteKey || kc == juce::KeyPress::backspaceKey) { deleteProjectAt(projectIndex_); return true; }
        return true;
    }

    if (perfSetBrowser_) {
        const int pn = static_cast<int>(perfSetList_.size());
        if (perfSetMode_ == 1) {
            if (kc == juce::KeyPress::escapeKey) { perfSetMode_ = 0; repaint(); return true; }
            if (kc == juce::KeyPress::returnKey) { savePerfSetNamed(); return true; }
            if (kc == juce::KeyPress::backspaceKey) { perfSetName_ = perfSetName_.dropLastCharacters(1); repaint(); return true; }
            if (kc >= 32 && kc < 127) { perfSetName_ += juce::String::charToString(static_cast<char>(kc)); repaint(); return true; }
            return true;
        }
        if (kc == juce::KeyPress::escapeKey) { closePerfSetBrowser(); return true; }
        if (kc == juce::KeyPress::upKey) { if (pn > 0) perfSetIndex_ = (perfSetIndex_ + pn - 1) % pn; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { if (pn > 0) perfSetIndex_ = (perfSetIndex_ + 1) % pn; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey) { loadPerfSetAt(perfSetIndex_); return true; }
        if (kc == juce::KeyPress::deleteKey || kc == juce::KeyPress::backspaceKey) { deletePerfSetAt(perfSetIndex_); return true; }
        return true;
    }

    if (presetBrowser_) {
        const int pn = static_cast<int>(presetList_.size());
        if (presetMode_ == 1) {
            if (kc == juce::KeyPress::escapeKey) { presetMode_ = 0; repaint(); return true; }
            if (kc == juce::KeyPress::returnKey) { savePresetNamed(); return true; }
            if (kc == juce::KeyPress::backspaceKey) { presetName_ = presetName_.dropLastCharacters(1); repaint(); return true; }
            if (kc >= 32 && kc < 127) { presetName_ += juce::String::charToString(static_cast<char>(kc)); repaint(); return true; }
            return true;
        }
        if (kc == juce::KeyPress::escapeKey) { closePresetBrowser(); return true; }
        if (kc == juce::KeyPress::upKey) { if (pn > 0) presetIndex_ = (presetIndex_ + pn - 1) % pn; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { if (pn > 0) presetIndex_ = (presetIndex_ + 1) % pn; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey) { loadPresetAt(presetIndex_); return true; }
        if (kc == 's' || kc == 'S') { presetMode_ = 1; presetName_ = "PATCH-01"; repaint(); return true; }
        if (kc == juce::KeyPress::deleteKey || kc == juce::KeyPress::backspaceKey) { deletePresetAt(presetIndex_); return true; }
        return true;
    }

    if (perfMode_ && !projectBrowser_ && !perfSetBrowser_ && !presetBrowser_ && !ioModal_ && !mapModal_ && !vizModal_ && !optModal_ && !palModal_ && !help_ && !strataUserModal_) {
        if (kc == juce::KeyPress::upKey) { if (perfCursor_ >= 4) perfCursor_ -= 4; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { if (perfCursor_ < 12) perfCursor_ += 4; repaint(); return true; }
        if (kc == juce::KeyPress::leftKey) { if (perfCursor_ % 4 > 0) --perfCursor_; repaint(); return true; }
        if (kc == juce::KeyPress::rightKey) { if (perfCursor_ % 4 < 3) ++perfCursor_; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey) { queuePerfSlot(perfCursor_); repaint(); return true; }
        if (kc == juce::KeyPress::spaceKey) { perfRunning_ = !perfRunning_; if (perfRunning_) perfLastTimerSec_ = juce::Time::getMillisecondCounterHiRes() * 0.001; repaint(); return true; }
    }

    const int n = session_.profile.activeChannels;
    auto setTab = [this](int t) {
        perfMode_ = false;
        tab_ = t;
        focusLevel_ = 0;
        engine_.setActiveTab(uiTabToEngineTab(t));
    };
    auto cycleTab = [this, setTab](int d) { setTab((tab_ + d + 6) % 6); };

    if (kc == juce::KeyPress::F1Key) { perfMode_ = false; setTab(0); repaint(); return true; }
    if (kc == juce::KeyPress::F2Key) { perfMode_ = false; setTab(1); repaint(); return true; }
    if (kc == juce::KeyPress::F3Key) { perfMode_ = false; setTab(2); repaint(); return true; }
    if (kc == juce::KeyPress::F4Key) { perfMode_ = false; setTab(3); repaint(); return true; }
    if (kc == juce::KeyPress::F5Key) { perfMode_ = false; setTab(4); repaint(); return true; }
    if (kc == juce::KeyPress::F6Key) { perfMode_ = false; setTab(5); syncSeqOctaveForTrack(selectedChannel_); repaint(); return true; }
    if (kc == juce::KeyPress::F7Key) { perfMode_ = !perfMode_; repaint(); return true; }

    if (tab_ == 5 && !perfMode_ && !optModal_ && !palModal_ && !choicePopup_.open && !projectBrowser_ && !presetBrowser_ && !vizModal_ && !ioModal_ && !mapModal_ && !strataUserModal_) {
        if (kc == ' ') { engine_.setSequencerPlaying(!engine_.isSequencerPlaying()); repaint(); return true; }
        if (kc == 'a' || kc == 'A') { handleHit(H_SEQ_NOTE_ACC, 0); return true; }
        if (kc == 's' || kc == 'S') { handleHit(H_SEQ_NOTE_SLD, 0); return true; }
        if (kc == '[') { selectedChannel_ = (selectedChannel_ + session_.profile.activeChannels - 1) % std::max(1, session_.profile.activeChannels); selectedTrack_ = selectedChannel_; engine_.setFocusTrack(selectedTrack_); syncSeqOctaveForTrack(selectedChannel_); repaint(); return true; }
        if (kc == ']') { selectedChannel_ = (selectedChannel_ + 1) % std::max(1, session_.profile.activeChannels); selectedTrack_ = selectedChannel_; engine_.setFocusTrack(selectedTrack_); syncSeqOctaveForTrack(selectedChannel_); repaint(); return true; }
        auto& pat = engine_.trackPattern(selectedChannel_);
        if (kc == juce::KeyPress::leftKey) {
            if (seqCursorStep_ > 0) --seqCursorStep_; else seqCursorStep_ = 0;
            seqPage_ = seqCursorStep_ / 16;
            repaint(); return true;
        }
        if (kc == juce::KeyPress::rightKey) {
            if (seqCursorStep_ < pat.numSteps - 1) ++seqCursorStep_;
            seqPage_ = seqCursorStep_ / 16;
            repaint(); return true;
        }
        if (kc == juce::KeyPress::deleteKey || kc == juce::KeyPress::backspaceKey) {
            auto& pat2 = engine_.trackPattern(selectedChannel_);
            int step = seqCursorStep_;
            int pitch = seqCursorPitch_;
            bool exists = false; int foundStep = step;
            for (const auto& n : pat2.notes) if (n.active && n.note == pitch && step >= n.step && step < n.step + n.length) { exists = true; foundStep = n.step; break; }
            if (exists) {
                pat2.removeNote(static_cast<uint8_t>(foundStep), static_cast<uint8_t>(pitch));
                if (seqSelectedStep_ == foundStep && seqSelectedPitch_ == pitch) { seqSelectedStep_ = -1; seqSelectedPitch_ = -1; seqSelectedNoteIdx_ = -1; }
                session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat2;
                engine_.setTrackPattern(selectedChannel_, pat2);
            }
            repaint(); return true;
        }
        if (kc == juce::KeyPress::upKey) {
            if (seqCursorPitch_ < 127) ++seqCursorPitch_;
            while (seqCursorPitch_ > seqOctave_ * 12 + 12 && seqOctave_ < 9) ++seqOctave_;
            seqOctavePerTrack_[static_cast<size_t>(selectedChannel_)] = seqOctave_;
            repaint(); return true;
        }
        if (kc == juce::KeyPress::downKey) {
            if (seqCursorPitch_ > 0) --seqCursorPitch_;
            while (seqCursorPitch_ < seqOctave_ * 12 && seqOctave_ > 0) --seqOctave_;
            seqOctavePerTrack_[static_cast<size_t>(selectedChannel_)] = seqOctave_;
            repaint(); return true;
        }
        if (kc == juce::KeyPress::returnKey) {
            int step = seqCursorStep_;
            int pitch = seqCursorPitch_;
            seqCursorStep_ = step; seqCursorPitch_ = pitch;
            // toggle
            bool exists = false; int foundIdx = -1; int foundStep = step;
            for (int i = 0; i < kMaxSeqNotes; ++i) {
                auto& n = pat.notes[static_cast<size_t>(i)];
                if (n.active && n.note == pitch && step >= n.step && step < n.step + n.length) { exists = true; foundIdx = i; foundStep = n.step; break; }
            }
            if (exists) {
                if (seqSelectedStep_ != foundStep || seqSelectedPitch_ != pitch) {
                    seqSelectedStep_ = foundStep; seqSelectedPitch_ = pitch; seqSelectedNoteIdx_ = foundIdx;
                } else {
                    pat.removeNote(static_cast<uint8_t>(foundStep), static_cast<uint8_t>(pitch));
                    seqSelectedStep_ = -1; seqSelectedPitch_ = -1; seqSelectedNoteIdx_ = -1;
                }
            } else {
                pat.addNote(static_cast<uint8_t>(step), static_cast<uint8_t>(pitch), seqDefaultLen_, seqDefaultVel_, seqDefaultAcc_, seqDefaultSld_);
                seqSelectedStep_ = step; seqSelectedPitch_ = pitch;
                seqSelectedNoteIdx_ = -1;
                for (int i = 0; i < kMaxSeqNotes; ++i) if (pat.notes[static_cast<size_t>(i)].active && pat.notes[static_cast<size_t>(i)].step == step && pat.notes[static_cast<size_t>(i)].note == pitch) { seqSelectedNoteIdx_ = i; break; }
                if (seqAuditionPitch_ >= 0) engine_.auditionNote(selectedChannel_, seqAuditionPitch_, 0, false);
                engine_.auditionNote(selectedChannel_, pitch, 100, true);
                seqAuditionPitch_ = pitch;
                seqAuditionTicks_ = 6;
            }
            session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat;
            engine_.setTrackPattern(selectedChannel_, pat);
            repaint(); return true;
        }
        if (kc == juce::KeyPress::backspaceKey || kc == juce::KeyPress::deleteKey) {
            auto& pat2 = engine_.trackPattern(selectedChannel_);
            int step = seqCursorStep_;
            int pitch = seqCursorPitch_;
            bool exists = false;
            for (const auto& n : pat2.notes) if (n.active && n.step == step && n.note == pitch) { exists = true; break; }
            if (exists) {
                pat2.removeNote(static_cast<uint8_t>(step), static_cast<uint8_t>(pitch));
                if (seqSelectedStep_ == step && seqSelectedPitch_ == pitch) { seqSelectedStep_ = -1; seqSelectedPitch_ = -1; seqSelectedNoteIdx_ = -1; }
                session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat2;
                engine_.setTrackPattern(selectedChannel_, pat2);
            } else if (seqSelectedStep_ >= 0 && seqSelectedPitch_ >= 0) {
                pat2.removeNote(static_cast<uint8_t>(seqSelectedStep_), static_cast<uint8_t>(seqSelectedPitch_));
                session_.channelPatterns[static_cast<size_t>(selectedChannel_)] = pat2;
                engine_.setTrackPattern(selectedChannel_, pat2);
                seqSelectedStep_ = -1; seqSelectedPitch_ = -1; seqSelectedNoteIdx_ = -1;
            }
            repaint(); return true;
        }
    }
    if (kc == 'q' || kc == 'Q') { cycleTab(-1); repaint(); return true; }
    if (kc == 'e' || kc == 'E') { cycleTab(1); repaint(); return true; }
    if (kc == juce::KeyPress::tabKey) { cycleTab(key.getModifiers().isShiftDown() ? -1 : 1); repaint(); return true; }

    if (kc >= '1' && kc <= '8') {
        const int d = kc - '1';
        if (lastHotkey_ == d && hotkeyCountdown_ > 0) trackBank_ ^= 1;
        lastHotkey_ = d;
        hotkeyCountdown_ = 12;
        const int nCh = session_.profile.activeChannels;
        int sel = trackBank_ * 8 + d;
        if (sel >= kNumTracks) sel %= kNumTracks;
        selectedTrack_ = sel;
        selectedChannel_ = (nCh > 0) ? (sel % nCh) : 0;
        engine_.setFocusTrack(selectedTrack_);
        lastFlwChannel_ = -1;
        repaint();
        return true;
    }

    const bool up = (kc == juce::KeyPress::upKey);
    const bool down = (kc == juce::KeyPress::downKey);
    const bool left = (kc == juce::KeyPress::leftKey);
    const bool right = (kc == juce::KeyPress::rightKey);

    if (focusLevel_ == 0) {
        if (left || right) { cycleTab(right ? 1 : -1); repaint(); return true; }
        if (down || kc == juce::KeyPress::returnKey) {
            focusLevel_ = 1; gridRow_ = 0; gridCol_ = 0; tracksFocus_ = 0;
            repaint(); return true;
        }
    } else if (focusLevel_ == 1) {
        if (kc == juce::KeyPress::escapeKey) { focusLevel_ = 0; repaint(); return true; }
        if (tab_ == 0) {
            int cols = 4, rows = (n + 3) / 4;
            int col = tracksFocus_ % cols, row = tracksFocus_ / cols;
            if (up && row == 0) { focusLevel_ = 0; repaint(); return true; }
            if (left) col = (col + cols - 1) % cols;
            else if (right) col = (col + 1) % cols;
            else if (up) row = (row + rows - 1) % rows;
            else if (down) row = (row + 1) % rows;
            else if (kc == juce::KeyPress::returnKey) {
                selectedChannel_ = tracksFocus_; lastFlwChannel_ = -1; setTab(1); repaint(); return true;
            } else if (kc == juce::KeyPress::backspaceKey || kc == juce::KeyPress::deleteKey) {
            }
            tracksFocus_ = row * cols + col;
            if (tracksFocus_ >= n) tracksFocus_ = (tracksFocus_ + n - 1) % n;
            repaint(); return true;
        }
        int cols, rows; gridDims(cols, rows);
        if (up && gridRow_ == 0) { focusLevel_ = 0; repaint(); return true; }
        if (left) {
            if (gridCol_ == 0 && ((tab_ == 1 && page_ != 2) || tab_ == 3)) {
                if (tab_ == 1) cyclePage(-1);
                else if (tab_ == 3) { lfoPage_ = (lfoPage_ + 2) % 3; engine_.setActiveLfoPage(lfoPage_); }
                int c2, r2; gridDims(c2, r2);
                gridCol_ = c2 - 1;
                if (gridRow_ >= r2) gridRow_ = r2 - 1;
            } else {
                gridCol_ = (gridCol_ + cols - 1) % cols;
            }
        } else if (right) {
            if (gridCol_ == cols - 1 && ((tab_ == 1 && page_ != 2) || tab_ == 3)) {
                if (tab_ == 1) cyclePage(1);
                else if (tab_ == 3) { lfoPage_ = (lfoPage_ + 1) % 3; engine_.setActiveLfoPage(lfoPage_); }
                gridCol_ = 0;
                int c2, r2; gridDims(c2, r2);
                if (gridRow_ >= r2) gridRow_ = r2 - 1;
            } else {
                gridCol_ = (gridCol_ + 1) % cols;
            }
        } else if (up) {
            if (gridRow_ > 0) gridRow_--;
        } else if (down) {
            gridRow_ = (gridRow_ + 1) % rows;
        } else if (kc == juce::KeyPress::returnKey) {
            const Module* mod = engine_.module(selectedChannel_);
            if (tab_ == 2 && (!mod || !mod->supportsArp())) { repaint(); return true; }
            if (tab_ == 1 && mod && mod->machineChoiceParamIndex() >= 0) {
                int k, s; focusedSlot(k, s);
                if (!mod->isParamSlotActive(s, currentMachineChoice())) { repaint(); return true; }
            }
            if (tab_ == 1 && page_ == 2) {
                const Module* m2 = engine_.module(selectedChannel_);
                int k, s; focusedSlot(k, s);
                if (m2 == nullptr || s < 0 || s >= m2->numConfigParams()) { repaint(); return true; }
            }
            int k, s; focusedSlot(k, s);
            const int N = discreteChoiceCount(k, s);
            if (N > 4) {
                int ax, ay, aw, ah; focusedRect(ax, ay, aw, ah);
                int ptab = (tab_ == 1) ? (page_ == 2 ? 5 : 0) : (tab_ == 2) ? 1 : (tab_ == 3) ? 2 : (tab_ == 5) ? 3 : -1;
                if (ptab >= 0) tryOpenChoicePopup(ptab, s, ax, ay, aw, ah);
            } else {
                focusLevel_ = 2;
            }
            repaint(); return true;
        } else if (kc == juce::KeyPress::backspaceKey || kc == juce::KeyPress::deleteKey) {
            int k, s; focusedSlot(k, s);
            resetParamDefault(k, s);
            repaint(); return true;
        }
        repaint(); return true;
    } else {
        int k, s; focusedSlot(k, s);
        const int N = discreteChoiceCount(k, s);
        const bool shift = key.getModifiers().isShiftDown();
        if (kc == juce::KeyPress::returnKey || kc == juce::KeyPress::escapeKey) {
            focusLevel_ = 1; repaint(); return true;
        }
        if (kc == juce::KeyPress::backspaceKey || kc == juce::KeyPress::deleteKey) {
            resetParamDefault(k, s); repaint(); return true;
        }
        const bool inc = up || right || kc == '+' || kc == '=' || kc == juce::KeyPress::pageUpKey;
        const bool dec = down || left || kc == '-' || kc == '_' || kc == juce::KeyPress::pageDownKey;
        if (inc) {
            if (N > 0) {
                float cur = getParamNorm(k, s);
                int ci = std::clamp(static_cast<int>(std::floor(std::clamp(cur, 0.0f, 0.999999f) * N)), 0, N - 1);
                ci = (ci + 1) % N;
                float nv = (N <= 1) ? 0.0f : (ci + 0.5f) / N;
                applyParamNorm(k, s, nv);
            } else {
                float cur = getParamNorm(k, s);
                float step = (kc == juce::KeyPress::pageUpKey) ? (1.0f / 16.0f) : (shift ? (1.0f / 256.0f) : (1.0f / 64.0f));
                applyParamNorm(k, s, std::clamp(cur + step, 0.0f, 1.0f));
            }
            repaint(); return true;
        }
        if (dec) {
            if (N > 0) {
                float cur = getParamNorm(k, s);
                int ci = std::clamp(static_cast<int>(std::floor(std::clamp(cur, 0.0f, 0.999999f) * N)), 0, N - 1);
                ci = (ci - 1 + N) % N;
                float nv = (N <= 1) ? 0.0f : (ci + 0.5f) / N;
                applyParamNorm(k, s, nv);
            } else {
                float cur = getParamNorm(k, s);
                float step = (kc == juce::KeyPress::pageDownKey) ? (1.0f / 16.0f) : (shift ? (1.0f / 256.0f) : (1.0f / 64.0f));
                applyParamNorm(k, s, std::clamp(cur - step, 0.0f, 1.0f));
            }
            repaint(); return true;
        }
        return true;
    }

    if (up || kc == 'a' || kc == 'b' || kc == ' ') { cyclePage(1); }
    else if (kc == '[' || kc == ',') { selectedChannel_ = (selectedChannel_ + n - 1) % n; lastFlwChannel_ = -1; }
    else if (kc == ']' || kc == '.') { selectedChannel_ = (selectedChannel_ + 1) % n; lastFlwChannel_ = -1; }
    else if (kc == 'm' || kc == 'M') { if (!tryOpenModulePopup(198, 0, 105, 16)) handleHit(H_MODULE, 0); }
    else if (kc == 'p' || kc == 'P') handleHit(H_PRS, 0);
    else if (kc == 'i' || kc == 'I') handleHit(H_IO, 0);
    else if (kc == 'l' || kc == 'L') handleHit(H_MAP, 0);
    else if (kc == 'o' || kc == 'O') handleHit(H_PAL, 0);
    else if (kc == 'g' || kc == 'G') { optModal_ = !optModal_; optCursor_ = 0; }
    else if (kc == 'f' || kc == 'F') flw_ = !flw_;
    else if (kc == 'c' || kc == 'C') { ccFocusScreen_ = !ccFocusScreen_; engine_.setCcFocus(ccFocusScreen_ ? 1 : 0); session_.ccFocus = ccFocusScreen_; }
    else if (kc == 'u' || kc == 'U') { usbSend_ = !usbSend_; engine_.setUsbSend(usbSend_); session_.usbSend = usbSend_; }
    else if (kc == '?' || kc == 'h' || kc == 'H') help_ = !help_;
    else if (kc == 'r' || kc == 'R') {
        if (recorder_.isRecording()) recorder_.stop();
        else { recorder_.setRecordingsDir(session_.recordingsDir.empty() ? juce::File() : juce::File(juce::String(session_.recordingsDir))); recorder_.start(); }
    }
    else if (kc == 'v' || kc == 'V') viz_.cycleMode(1);
    else if (kc == 'k' || kc == 'K') { engine_.setCcPickup(!engine_.ccPickup()); session_.ccPickup = engine_.ccPickup(); }
    else return false;
    repaint();
    return true;
}

void ExpanderEditor::writeDragToSession(int kind, int slot, float v) {
    if (kind == 4) return;
    const int c = selectedChannel_;
    const int t = selectedTrack_;
    if (kind == 1) {
        if (tab_ == 2) {
            if (slot >= 0 && slot < 8) session_.channelArp[static_cast<size_t>(c)][static_cast<size_t>(slot)] = v;
        } else {
            if (slot >= 0 && slot < 16) session_.channelParam[static_cast<size_t>(c)][static_cast<size_t>(slot)] = v;
        }
    } else if (kind == 2) {
        if (fxPage_ == 1) {
            if (slot >= 0 && slot < 8) session_.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(slot)] = v;
        } else {
            switch (slot) {
                case 0: session_.trackGain[static_cast<size_t>(t)] = v * 2.0; break;
                case 1: session_.trackLow[static_cast<size_t>(t)] = v * 48.0 - 24.0; break;
                case 2: session_.trackMid[static_cast<size_t>(t)] = v * 48.0 - 24.0; break;
                case 3: session_.trackHigh[static_cast<size_t>(t)] = v * 48.0 - 24.0; break;
                case 4: session_.trackDrive[static_cast<size_t>(t)] = v; break;
                case 5: session_.trackSendDelay[static_cast<size_t>(t)] = v; break;
                case 6: session_.trackSendReverb[static_cast<size_t>(t)] = v; break;
                case 7: session_.trackPan[static_cast<size_t>(t)] = v * 2.0 - 1.0; break;
                default: break;
            }
        }
    } else if (kind == 6) {
        if (slot >= 0 && slot < 8) session_.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(slot)] = v;
    } else {
        switch (slot) {
            case 0: session_.delayDivision = v * 2.0; break;
            case 1: session_.delayFeedback = v * 0.95; break;
            case 2: session_.delayMix = v; break;
            case 3: session_.reverbSize = v; break;
            case 4: session_.reverbMix = v; break;
            case 5: session_.delayDamping = v; break;
            case 6: session_.reverbDecay = v; break;
            case 7: session_.reverbDamping = v; break;
            case 8: session_.masterScSource = static_cast<int>(std::lround(v * 32.0)); break;
            case 9: session_.masterAttack = 0.5 * std::pow(200.0, v); break;
            case 10: session_.masterRelease = 15.0 * std::pow(80.0, v); break;
            case 11: session_.masterScHpf = v * 2000.0; break;
            case 12: session_.masterCompMix = v; break;
            case 13: session_.masterThreshold = -40.0 + v * 40.0; break;
            case 14: session_.masterRatio = 1.0 + v * 19.0; break;
            case 15: session_.masterGain = v * 48.0 - 24.0; break;
            default: break;
        }
    }
}

float ExpanderEditor::getParamNorm(int kind, int slot) const {
    const int ch = selectedChannel_;
    if (kind == 1) {
        if (tab_ == 2) {
            float v = engine_.arpMirror(ch, slot);
            if (v < 0.0f && slot >= 0 && slot < 8) v = static_cast<float>(session_.channelArp[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
            if (v < 0.0f) v = 0.0f;
            return std::clamp(v, 0.0f, 1.0f);
        }
        float v = engine_.paramMirror(ch, slot);
        if (v < 0.0f && slot >= 0 && slot < 16) v = static_cast<float>(session_.channelParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
        if (v < 0.0f) v = 0.5f;
        return std::clamp(v, 0.0f, 1.0f);
    } else if (kind == 2) {
        if (fxPage_ == 1) {
            float v = engine_.insertMirror(selectedTrack_, slot);
            if (v < 0.0f && slot >= 0 && slot < 8)
                v = static_cast<float>(session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(slot)]);
            if (v < 0.0f) v = 0.5f;
            return std::clamp(v, 0.0f, 1.0f);
        }
        float v = engine_.fxMirror(slot);
        if (v < 0.0f) {
            const int t = selectedTrack_;
            switch (slot) {
                case 0: v = session_.trackGain[static_cast<size_t>(t)] / 2.0f; break;
                case 1: v = (session_.trackLow[static_cast<size_t>(t)] + 24.0f) / 48.0f; break;
                case 2: v = (session_.trackMid[static_cast<size_t>(t)] + 24.0f) / 48.0f; break;
                case 3: v = (session_.trackHigh[static_cast<size_t>(t)] + 24.0f) / 48.0f; break;
                case 4: v = session_.trackDrive[static_cast<size_t>(t)]; break;
                case 5: v = session_.trackSendDelay[static_cast<size_t>(t)]; break;
                case 6: v = session_.trackSendReverb[static_cast<size_t>(t)]; break;
                case 7: v = (session_.trackPan[static_cast<size_t>(t)] + 1.0f) / 2.0f; break;
                default: v = 0.5f; break;
            }
        }
        return std::clamp(v, 0.0f, 1.0f);
    } else if (kind == 3) {
        float v = engine_.masterMirror(slot);
        if (v < 0.0f) {
            const int i = slot % 8;
            const bool page0 = (slot < 8);
            if (page0) {
                switch (i) {
                    case 0: v = session_.delayDivision / 2.0f; break;
                    case 1: v = session_.delayFeedback / 0.95f; break;
                    case 2: v = session_.delayMix; break;
                    case 3: v = session_.reverbSize; break;
                    case 4: v = session_.reverbMix; break;
                    case 5: v = session_.delayDamping; break;
                    case 6: v = session_.reverbDecay; break;
                    case 7: v = session_.reverbDamping; break;
                    default: v = 0.5f; break;
                }
            } else {
                switch (i) {
                    case 0: v = engine_.masterScSource() / 32.0f; break;
                    case 1: v = std::log(std::max(0.5, session_.masterAttack) / 0.5) / std::log(200.0); break;
                    case 2: v = std::log(std::max(15.0, session_.masterRelease) / 15.0) / std::log(80.0); break;
                    case 3: v = session_.masterScHpf / 2000.0f; break;
                    case 4: v = session_.masterCompMix; break;
                    case 5: v = (session_.masterThreshold + 40.0f) / 40.0f; break;
                    case 6: v = (session_.masterRatio - 1.0f) / 19.0f; break;
                    case 7: v = (session_.masterGain + 24.0f) / 48.0f; break;
                    default: v = 0.5f; break;
                }
            }
        }
        return std::clamp(v, 0.0f, 1.0f);
    } else if (kind == 4) {
        float v = engine_.lfoMirror(ch, slot);
        if (v < 0.0f && slot >= 0 && slot < 24) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
        if (v < 0.0f) v = 0.0f;
        return std::clamp(v, 0.0f, 1.0f);
    } else if (kind == 5) {
        float v = engine_.configMirror(ch, slot);
        if (v < 0.0f && slot >= 0 && slot < 8) v = static_cast<float>(session_.channelConfigParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
        if (v < 0.0f) v = 0.5f;
        return std::clamp(v, 0.0f, 1.0f);
    } else if (kind == 6) {
        float v = engine_.insertMirror(selectedTrack_, slot);
        if (v < 0.0f && slot >= 0 && slot < 8)
            v = static_cast<float>(session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(slot)]);
        if (v < 0.0f) v = 0.5f;
        return std::clamp(v, 0.0f, 1.0f);
    }
    return 0.5f;
}

void ExpanderEditor::applyParamNorm(int kind, int slot, float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    const int ch = selectedChannel_;
    if (kind == 1) {
        if (tab_ == 2) {
            if (slot < 0 || slot >= 8) return;
            engine_.setChannelArpParam(ch, slot, v);
            engine_.setArpMirror(ch, slot, v);
            session_.channelArp[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = v;
        } else {
            if (slot < 0 || slot >= 16) return;
            engine_.setChannelParam(ch, slot, v);
            engine_.setParamMirror(ch, slot, v);
            session_.channelParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = v;
        }
    } else if (kind == 2) {
        if (slot < 0 || slot >= 8) return;
        engine_.setFocusTrack(selectedTrack_);
        engine_.setTrackFxParam(slot, v);
        writeDragToSession(2, slot, v);
    } else if (kind == 3) {
        if (slot < 0 || slot >= 16) return;
        engine_.setMasterFxParam(slot, v);
        writeDragToSession(3, slot, v);
    } else if (kind == 4) {
        if (slot < 0 || slot >= 24) return;
        engine_.setChannelLfoParam(ch, slot, v);
        engine_.setLfoMirror(ch, slot, v);
        session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = v;
    } else if (kind == 5) {
        if (slot < 0 || slot >= 8) return;
        engine_.setChannelConfigParam(ch, slot, v);
        engine_.setConfigMirror(ch, slot, v);
        session_.channelConfigParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = v;
    } else if (kind == 6) {
        if (slot < 0 || slot >= 8) return;
        engine_.setTrackInsertParam(selectedTrack_, slot, v);
        session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(slot)] = v;
    }
}

void ExpanderEditor::resetParamDefault(int kind, int slot) {
    if (kind == 1) {
        if (tab_ == 2) {
            static const double arpDef[8] = {0.0, 0.0, 0.25, 0.0, 0.444, 0.0, 0.0, 0.4};
            if (slot >= 0 && slot < 8) applyParamNorm(1, slot, static_cast<float>(arpDef[slot]));
        } else {
            const Module* m = engine_.module(selectedChannel_);
            if (m && slot >= 0 && slot < m->numParams()) {
                const ParamSpec& ps = m->params()[static_cast<size_t>(slot)];
                applyParamNorm(1, slot, static_cast<float>(valueToNorm(ps, ps.def)));
            }
        }
    } else if (kind == 2) {
        static const float def[8] = {0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 0.5f};
        if (slot >= 0 && slot < 8) applyParamNorm(2, slot, def[slot]);
    } else if (kind == 3) {
        static const float def0[8] = {0.5f, 0.368421f, 0.3f, 0.75f, 0.25f, 0.4f, 0.75f, 0.4f};
        static const float def1[8] = {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.55f, 0.157895f, 0.5f};
        if (slot >= 0 && slot < 16) {
            const int i = slot % 8;
            applyParamNorm(3, slot, (slot < 8) ? def0[i] : def1[i]);
        }
    } else if (kind == 4) {
        static const double lfoDef[8] = {0.0, 0.0, 0.5, 3.0 / 7.0, 0.5, 0.0, 0.0, 0.5};
        if (slot >= 0 && slot < 16) applyParamNorm(4, slot, static_cast<float>(lfoDef[slot % 8]));
    } else if (kind == 5) {
        const Module* m = engine_.module(selectedChannel_);
        if (m && slot >= 0 && slot < m->numConfigParams()) {
            const ParamSpec& ps = m->configParams()[static_cast<size_t>(slot)];
            applyParamNorm(5, slot, static_cast<float>(valueToNorm(ps, ps.def)));
        } else if (slot >= 0 && slot < 8) {
            applyParamNorm(5, slot, 0.5f);
        }
    } else if (kind == 6) {
        if (slot >= 0 && slot < 8) {
            const int insT = engine_.trackInsertType(selectedTrack_);
            auto specs = TrackInsert::paramSpecs(insT);
            const float def = static_cast<float>(valueToNorm(specs[static_cast<size_t>(slot)], specs[static_cast<size_t>(slot)].def));
            applyParamNorm(6, slot, def);
            if (slot == 7) {
                session_.trackDrive[static_cast<size_t>(selectedTrack_)] = def;
            }
        }
    }
}

int ExpanderEditor::discreteChoiceCount(int kind, int slot) const {
    if (kind == 1) {
        if (tab_ == 2) {
            if (slot == 0) return 3;
            if (slot == 1) return 6;
            if (slot == 2) return 8;
            if (slot == 3) return 4;
            if (slot == 6) return 3;
            return 0;
        }
        const Module* m = engine_.module(selectedChannel_);
        if (!m || slot < 0 || slot >= m->numParams()) return 0;
        const ParamSpec& ps = m->params()[static_cast<size_t>(slot)];
        int dc = m->dynamicChoiceCount(slot);
        if (dc > 0) return dc;
        if (ps.hint == WidgetHint::Choice) {
            return ps.numChoices > 0 ? ps.numChoices : choiceCount(ps.name);
        }
        return 0;
    } else if (kind == 2) {
        return 0;
    } else if (kind == 3) {
        if (slot == 0) return 12;
        if (slot == 8) return 33;
        return 0;
    } else if (kind == 4) {
        const int i = slot % 8;
        if (i == 0) return 25;
        if (i == 1) return 7;
        if (i == 3) return 8;
        if (i == 6) return 4;
        return 0;
    } else if (kind == 5) {
        const Module* m = engine_.module(selectedChannel_);
        if (!m || slot < 0 || slot >= m->numConfigParams()) return 0;
        const ParamSpec& ps = m->configParams()[static_cast<size_t>(slot)];
        if (ps.hint == WidgetHint::Choice) return ps.numChoices > 0 ? ps.numChoices : choiceCount(ps.name);
        return 0;
    } else if (kind == 6) {
        const int insT = engine_.trackInsertType(selectedTrack_);
        auto specs = TrackInsert::paramSpecs(insT);
        if (slot >= 0 && slot < 8) {
            const ParamSpec& ps = specs[static_cast<size_t>(slot)];
            if (ps.hint == WidgetHint::Choice) return ps.numChoices > 0 ? ps.numChoices : choiceCount(ps.name);
            return 0;
        }
        return 0;
    }
    return 0;
}

void ExpanderEditor::gridDims(int& outCols, int& outRows) const {
    const int n = session_.profile.activeChannels;
    if (tab_ == 0) { outCols = 4; outRows = (n + 3) / 4; return; }
    if (tab_ == 1 && page_ == 0) {
        const Module* m = engine_.module(selectedChannel_);
        if (m != nullptr && std::string(m->id()) == "strata") { outCols = 2; outRows = 4; return; }
    }
    outCols = 4; outRows = 2;
}

void ExpanderEditor::focusedSlot(int& outKind, int& outAbsSlot) const {
    if (tab_ == 0) { outKind = 0; outAbsSlot = tracksFocus_; return; }
    if (tab_ == 1) {
        if (page_ == 2) { outKind = 5; outAbsSlot = gridRow_ * 4 + gridCol_; return; }
        const Module* m = engine_.module(selectedChannel_);
        const bool strataA = (page_ == 0 && m != nullptr && std::string(m->id()) == "strata");
        if (strataA) {
            outKind = 1; outAbsSlot = gridRow_ * 2 + gridCol_; return;
        }
        outKind = 1; outAbsSlot = page_ * 8 + gridRow_ * 4 + gridCol_; return;
    }
    if (tab_ == 2) { outKind = 1; outAbsSlot = gridRow_ * 4 + gridCol_; return; }
    if (tab_ == 3) { outKind = 4; outAbsSlot = lfoPage_ * 8 + gridRow_ * 4 + gridCol_; return; }
    if (tab_ == 4) { outKind = 2; outAbsSlot = gridRow_ * 4 + gridCol_; return; }
    outKind = 0; outAbsSlot = 0;
}

void ExpanderEditor::focusedRect(int& ax, int& ay, int& aw, int& ah) const {
    if (tab_ == 0) {
        const int tw = 114, th = 60, gx = 6, gy = 40;
        int col = gridCol_, row = gridRow_;
        int idx = tracksFocus_;
        col = idx % 4; row = idx / 4;
        ax = gx + col * (tw + 3); ay = gy + row * (th + 3); aw = tw; ah = th; return;
    }
    if (tab_ == 1) {
        const Module* m = engine_.module(selectedChannel_);
        const bool strataA = (page_ == 0 && m != nullptr && std::string(m->id()) == "strata");
        if (strataA) {
            int i = gridRow_ * 2 + gridCol_;
            int cx = 6 + (i % 2) * 116;
            int cy = 40 + (i / 2) * 66;
            ax = cx; ay = cy + 10; aw = 110; ah = 32; return;
        }
    }
    int col = gridCol_, row = gridRow_;
    int x = 6 + col * 118;
    int y = 40 + row * 126;
    ax = x; ay = y + 12; aw = 108; ah = 60;
}

void ExpanderEditor::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    handleMouseDown(vx(e.x), vy(e.y));
}

void ExpanderEditor::handleMouseDown(int x, int y) {
    const bool modalOpen = palModal_ || optModal_ || vizModal_ || mapModal_ || ioModal_ || presetBrowser_ || help_ || choicePopup_.open || strataUserModal_ || projectBrowser_ || perfSetBrowser_ || perfHelpModal_;
    if (modalOpen) {
        dragParam_ = -1;
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
            const Hit& h = *it;
            if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
                if (h.action == H_MODAL_BG) {
                    if (palModal_) {
                        if (editingHexTarget_ != 0) { editingHexTarget_ = 0; repaint(); return; }
                        if (x < 20 || x >= 20 + 440 || y < 42 || y >= 42 + 276) { palModal_ = false; repaint(); }
                        return;
                    }
                    if (optModal_) {
                        if (x < 8 || x >= 8 + 464 || y < 14 || y >= 14 + 320) { optModal_ = false; repaint(); }
                        return;
                    }
                    if (vizModal_) {
                        if (x < 30 || x >= 30 + 420 || y < 38 || y >= 38 + 298) { vizModal_ = false; repaint(); }
                        return;
                    }
                    if (ioModal_) {
                        if (x < 60 || x >= 60 + 360 || y < 45 || y >= 45 + 270) { closeIoModal(); }
                        return;
                    }
                    if (mapModal_) {
                        if (x < 60 || x >= 60 + 360 || y < 45 || y >= 45 + 270) { mapModal_ = false; mapLearn_ = false; repaint(); }
                        return;
                    }
                    if (presetBrowser_) {
                        if (x < 60 || x >= 60 + 360 || y < 45 || y >= 45 + 270) { presetBrowser_ = false; presetMode_ = 0; repaint(); }
                        return;
                    }
                    if (projectBrowser_) {
                        if (x < 40 || x >= 40 + 400 || y < 42 || y >= 42 + 280) { projectBrowser_ = false; projectMode_ = 0; projectAssignPerfSlot_ = -1; repaint(); }
                        return;
                    }
                    if (perfSetBrowser_) {
                        if (x < 60 || x >= 60 + 360 || y < 45 || y >= 45 + 270) { perfSetBrowser_ = false; perfSetMode_ = 0; repaint(); }
                        return;
                    }
                    if (perfHelpModal_) {
                        if (x < 36 || x >= 36 + 408 || y < 40 || y >= 40 + 280) { perfHelpModal_ = false; repaint(); }
                        return;
                    }
                    if (help_) {
                        if (x < 30 || x >= 30 + 420 || y < 40 || y >= 40 + 280) { help_ = false; repaint(); }
                        return;
                    }
                    if (strataUserModal_) {
                        if (x < 10 || x >= 10 + 460 || y < 16 || y >= 16 + 300) { strataUserModal_ = false; repaint(); }
                        return;
                    }
                    return;
                }
                if (h.action == H_POPUP) { choicePopup_.open = false; repaint(); return; }
                if (h.action == H_POPUPITEM) { applyChoicePopup(h.arg); return; }
                if (h.action == H_PAL && h.arg >= 0 && h.arg <= 5) {
                    draggingPalSlider_ = h.arg;
                    const int sx = 20 + 60, sw = 160;
                    float t = std::clamp(float(x - sx) / float(std::max(1, sw - 1)), 0.0f, 1.0f);
                    int v = int(std::lround(t * 255.0f));
                    if (h.arg < 3) {
                        juce::Colour c = juce::Colour::fromString(juce::String(session_.customBg));
                        int rgb[3] = { c.getRed(), c.getGreen(), c.getBlue() };
                        rgb[h.arg] = v;
                        session_.customBg = juce::String::formatted("#%02X%02X%02X", rgb[0], rgb[1], rgb[2]).toStdString();
                    } else {
                        juce::Colour c = juce::Colour::fromString(juce::String(session_.customFg));
                        int rgb[3] = { c.getRed(), c.getGreen(), c.getBlue() };
                        rgb[h.arg-3] = v;
                        session_.customFg = juce::String::formatted("#%02X%02X%02X", rgb[0], rgb[1], rgb[2]).toStdString();
                    }
                    session_.palette = 16;
                    repaint();
                    return;
                }
                if (h.action == H_PAL && (h.arg == -5 || h.arg == -6)) {
                    editingHexTarget_ = (h.arg == -5) ? 1 : 2;
                    repaint();
                    return;
                }
                if (h.action == H_PAL && h.arg == -4) {
                    std::swap(session_.customBg, session_.customFg);
                    repaint();
                    return;
                }
                if (h.action == H_PAL && (h.arg == -2 || h.arg == -3)) {
                    session_.palette = (session_.palette + (h.arg==-2 ? 15 : 1)) % 17;
                    repaint();
                    return;
                }
                if (h.action == H_PAL && h.arg == -1) {
                    palModal_ = false; repaint(); return;
                }
                handleHit(h.action, h.arg);
                repaint();
                return;
            }
        }
        return;
    }
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        const Hit& h = *it;
        if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
            if (h.action == H_POPUP) { choicePopup_.open = false; repaint(); return; }
            if (h.action == H_POPUPITEM) { applyChoicePopup(h.arg); return; }

            if (h.action == H_MODULE) {
                if (tryOpenModulePopup(h.x, h.y, h.w, h.h)) return;
                handleHit(h.action, h.arg); return;
            }
            if (h.action == H_STRATA_3D) {
                draggingStrata3D_ = true;
                const int vx0=242, vy0=40, vw=232, vh=256;
                float t = std::clamp(float(x - vx0) / float(vw-1), 0.0f, 1.0f);
                float u = std::clamp(float(vy0 + vh - y) / float(vh-1), 0.0f, 1.0f);
                engine_.setChannelParam(selectedChannel_, 2, t);
                engine_.setChannelParam(selectedChannel_, 1, u);
                engine_.setParamMirror(selectedChannel_, 2, t);
                engine_.setParamMirror(selectedChannel_, 1, u);
                session_.channelParam[selectedChannel_][2] = t;
                session_.channelParam[selectedChannel_][1] = u;
                repaint(); return;
            }
            if (h.action == H_FX_INS_TYPE) {
                if (tryOpenChoicePopup(6, -1, h.x, h.y, h.w, h.h)) return;
            }
            if (h.action == H_PARAM || h.action == H_FX || h.action == H_MASTER || h.action == H_LFO || h.action == H_CFG) {
                const int ptab = (h.action == H_PARAM) ? (tab_ == 2 ? 1 : 0)
                          : (h.action == H_LFO) ? 2
                          : (h.action == H_MASTER) ? 3
                          : (h.action == H_CFG) ? 5
                          : (h.action == H_FX && tab_ == 4 && fxPage_ == 1) ? 6 : -1;
                if (ptab >= 0) {
                    const int pslot = h.arg;
                    if (tryOpenChoicePopup(ptab, pslot, h.x, h.y, h.w, h.h)) return;
                }
                if (h.action == H_PARAM && tab_ == 1) {
                    const Module* m = engine_.module(selectedChannel_);
                    if (m != nullptr && m->machineChoiceParamIndex() >= 0 &&
                        !m->isParamSlotActive(h.arg, currentMachineChoice()))
                        return;
                }
                if (h.action == H_CFG) {
                    const Module* m = engine_.module(selectedChannel_);
                    if (m == nullptr || h.arg < 0 || h.arg >= m->numConfigParams()) return;
                }
                dragParam_ = h.arg;
                dragKind_ = (h.action == H_PARAM) ? 1
                           : (h.action == H_FX && tab_ == 4 && fxPage_ == 1) ? 6
                           : (h.action == H_FX) ? 2
                           : (h.action == H_MASTER) ? 3
                           : (h.action == H_CFG) ? 5 : 4;
                dragStartX_ = x; dragStartY_ = y; dragLastX_ = x; dragLastY_ = y;
                dragVal_ = getParamNorm(dragKind_, dragParam_);
                dragMoved_ = false;
                repaint();
                return;
            }
            if (h.action == H_BPM) {
                dragKind_ = 7; dragParam_ = 0; dragStartY_ = y; dragLastY_ = y;
                dragVal_ = static_cast<float>(session_.delayBpm); dragMoved_ = false;
                repaint(); return;
            }
            if (h.action == H_DEVICE) {
                if (tryOpenChoicePopup(10, -1, h.x, h.y, h.w, h.h)) return;
            }
            if (h.action == H_BPM) {
                dragKind_ = 7; dragParam_ = 0; dragStartY_ = y; dragLastY_ = y;
                dragVal_ = static_cast<float>(session_.delayBpm); dragMoved_ = false;
                repaint(); return;
            }
            handleHit(h.action, h.arg);
            return;
        }
    }
}

void ExpanderEditor::mouseDrag(const juce::MouseEvent& e) {
    const int x = vx(e.x);
    const int y = vy(e.y);
    if (palModal_ && draggingPalSlider_ >= 0) {
        const int sx = 20 + 60, sw = 160;
        float t = std::clamp(float(x - sx) / float(std::max(1, sw - 1)), 0.0f, 1.0f);
        int v = int(std::lround(t * 255.0f));
        int idx = draggingPalSlider_;
        if (idx < 3) {
            juce::Colour c = juce::Colour::fromString(juce::String(session_.customBg));
            int rgb[3] = { c.getRed(), c.getGreen(), c.getBlue() };
            rgb[idx] = v;
            session_.customBg = juce::String::formatted("#%02X%02X%02X", rgb[0], rgb[1], rgb[2]).toStdString();
        } else {
            juce::Colour c = juce::Colour::fromString(juce::String(session_.customFg));
            int rgb[3] = { c.getRed(), c.getGreen(), c.getBlue() };
            rgb[idx-3] = v;
            session_.customFg = juce::String::formatted("#%02X%02X%02X", rgb[0], rgb[1], rgb[2]).toStdString();
        }
        session_.palette = 16;
        repaint();
        return;
    }
    if (draggingStrata3D_) {
        const int vx0=242, vy0=40, vw=232, vh=256;
        float t = std::clamp(float(x - vx0) / float(vw-1), 0.0f, 1.0f);
        float u = std::clamp(float(vy0 + vh - y) / float(vh-1), 0.0f, 1.0f);
        engine_.setChannelParam(selectedChannel_, 2, t);
        engine_.setChannelParam(selectedChannel_, 1, u);
        engine_.setParamMirror(selectedChannel_, 2, t);
        engine_.setParamMirror(selectedChannel_, 1, u);
        session_.channelParam[selectedChannel_][2] = t;
        session_.channelParam[selectedChannel_][1] = u;
        repaint(); return;
    }
    const bool modalOpen = palModal_ || optModal_ || vizModal_ || mapModal_ || ioModal_ || presetBrowser_ || help_ || choicePopup_.open || strataUserModal_ || projectBrowser_ || perfSetBrowser_ || perfHelpModal_;
    if (modalOpen) return;
    if (dragKind_ == 7) {
        if (std::abs(x - dragStartX_) > 2 || std::abs(y - dragStartY_) > 2) dragMoved_ = true;
        double newBpm = std::clamp(static_cast<double>(dragVal_) + (dragStartY_ - y) * 0.5, 20.0, 400.0);
        session_.delayBpm = newBpm;
        engine_.setDelayTempo(newBpm);
        repaint();
        return;
    }
    if (dragParam_ < 0) return;
    if (std::abs(x - dragStartX_) > 2 || std::abs(y - dragStartY_) > 2) dragMoved_ = true;
    float sens = e.mods.isShiftDown() ? 480.0f : 140.0f;
    float delta = (float(dragLastY_ - y) + 0.5f * float(x - dragLastX_)) / sens;
    dragVal_ = std::clamp(dragVal_ + delta, 0.0f, 1.0f);
    dragLastX_ = x; dragLastY_ = y;
    applyParamNorm(dragKind_, dragParam_, dragVal_);
    repaint();
}

void ExpanderEditor::mouseUp(const juce::MouseEvent& e) {
    (void)e;
    if (dragKind_ == 7 && !dragMoved_ && !g_midiClock.isActiveNow()) {
        bpmEditing_ = true; bpmInput_.clear(); repaint();
    }
    if (!dragMoved_ && dragParam_ >= 0) {
        const int N = discreteChoiceCount(dragKind_, dragParam_);
        if (N > 0 && N <= 4) {
            float cur = getParamNorm(dragKind_, dragParam_);
            int ci = (N <= 1) ? 0 : std::clamp(static_cast<int>(std::floor(std::clamp(cur,0.0f,0.999999f) * N)), 0, N-1);
            ci = (ci + 1) % N;
            float nv = (N <= 1) ? 0.0f : (ci + 0.5f) / N;
            applyParamNorm(dragKind_, dragParam_, nv);
        }
    }
    dragParam_ = -1; dragKind_ = 0; draggingPalSlider_ = -1; draggingStrata3D_ = false;
    dragMoved_ = false;
}

void ExpanderEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    const int x = vx(e.x), y = vy(e.y);
    const bool modalOpen = palModal_ || optModal_ || vizModal_ || mapModal_ || ioModal_ || presetBrowser_ || help_ || choicePopup_.open || strataUserModal_ || projectBrowser_ || perfSetBrowser_ || perfHelpModal_;
    if (modalOpen) return;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        const Hit& h = *it;
        if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
            if (h.action == H_BPM) { session_.delayBpm = 120.0; engine_.setDelayTempo(120.0); dragKind_ = 0; dragParam_ = -1; bpmEditing_ = false; repaint(); return; }
            if (h.action == H_PARAM || h.action == H_FX || h.action == H_MASTER || h.action == H_LFO || h.action == H_CFG) {
                const int kind = (h.action == H_PARAM) ? 1
                               : (h.action == H_FX && tab_ == 4 && fxPage_ == 1) ? 6
                               : (h.action == H_FX) ? 2
                               : (h.action == H_MASTER) ? 3 : (h.action == H_CFG) ? 5 : 4;
                const int slot = h.arg;
                if (h.action == H_PARAM && tab_ == 1) {
                    const Module* m = engine_.module(selectedChannel_);
                    if (m != nullptr && m->machineChoiceParamIndex() >= 0 &&
                        !m->isParamSlotActive(slot, currentMachineChoice())) return;
                }
                if (h.action == H_CFG) {
                    const Module* m = engine_.module(selectedChannel_);
                    if (m == nullptr || slot < 0 || slot >= m->numConfigParams()) return;
                }
                if (discreteChoiceCount(kind, slot) > 4) return;
                resetParamDefault(kind, slot);
                repaint();
            }
            return;
        }
    }
}

void ExpanderEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    const int x = vx(e.x), y = vy(e.y);
    const bool modalOpen = palModal_ || optModal_ || vizModal_ || mapModal_ || ioModal_ || presetBrowser_ || help_ || choicePopup_.open || strataUserModal_ || projectBrowser_ || perfSetBrowser_ || perfHelpModal_;
    if (modalOpen) return;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        const Hit& h = *it;
        if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
            if (h.action == H_BPM) {
                int delta = wheel.deltaY > 0 ? 1 : -1;
                if (e.mods.isShiftDown()) delta *= 5;
                session_.delayBpm = std::clamp(session_.delayBpm + delta, 20.0, 400.0);
                engine_.setDelayTempo(session_.delayBpm);
                repaint(); return;
            }
            if (h.action == H_PARAM || h.action == H_FX || h.action == H_MASTER || h.action == H_LFO || h.action == H_CFG) {
                const int kind = (h.action == H_PARAM) ? 1
                               : (h.action == H_FX && tab_ == 4 && fxPage_ == 1) ? 6
                               : (h.action == H_FX) ? 2
                               : (h.action == H_MASTER) ? 3
                               : (h.action == H_CFG) ? 5 : 4;
                const int slot = h.arg;
                if (h.action == H_PARAM && tab_ == 2) {
                    const Module* m = engine_.module(selectedChannel_);
                    if (m != nullptr && m->machineChoiceParamIndex() >= 0 &&
                        !m->isParamSlotActive(slot, currentMachineChoice())) return;
                }
                if (h.action == H_CFG) {
                    const Module* m = engine_.module(selectedChannel_);
                    if (m == nullptr || slot < 0 || slot >= m->numConfigParams()) return;
                }
                const int N = discreteChoiceCount(kind, slot);
                if (N > 0) {
                    float cur = getParamNorm(kind, slot);
                    int ci = std::clamp(static_cast<int>(std::floor(std::clamp(cur, 0.0f, 0.999999f) * N)), 0, N - 1);
                    int step = (wheel.deltaY > 0.0f) ? 1 : -1;
                    ci = std::clamp(ci + step, 0, N - 1);
                    float nv = (N <= 1) ? 0.0f : (ci + 0.5f) / N;
                    applyParamNorm(kind, slot, nv);
                } else {
                    float cur = getParamNorm(kind, slot);
                    float nudge = (wheel.deltaY > 0.0f ? 1.0f : -1.0f) * (e.mods.isShiftDown() ? 0.0025f : 0.015f);
                    applyParamNorm(kind, slot, std::clamp(cur + nudge, 0.0f, 1.0f));
                }
                repaint();
            }
            return;
        }
    }
}

void ExpanderEditor::mouseMove(const juce::MouseEvent& e) {
    if (!choicePopup_.open) return;
    const int x = vx(e.x), y = vy(e.y);
    int hov = -1;
    if (x >= choicePopup_.px && x < choicePopup_.px + choicePopup_.pw &&
        y >= choicePopup_.py && y < choicePopup_.py + choicePopup_.ph) {
        const int c = (x - choicePopup_.px) / choicePopup_.colW;
        const int r = (y - choicePopup_.py) / choicePopup_.rowH;
        hov = r * choicePopup_.cols + c;
        if (hov >= choicePopup_.numItems) hov = -1;
    }
    if (hov != choicePopup_.hoverIdx) { choicePopup_.hoverIdx = hov; repaint(); }
}

}  // namespace expander
