#include "ExpanderEditor.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <numeric>

#include "ModuleRegistry.h"
#include "MidiClock.h"
#include "MidiInputRouter.h"
#include "TrackInsert.h"
#include "ParameterMap.h"
#include "PopupLayout.h"
#include "assets/DinobyteFont.h"
#include "PdCurveShape.h"
#include <array>
#include "viz/VizRegistry.h"
#include "PresetStore.h"
#include "SessionRecorder.h"
#include "granular/GranularModule.h"
#include "strata/StrataModule.h"
#include "strata/WavetableBank.h"

namespace expander {

namespace {
// DINOBYTE 6x8 (assets::kDinobyte). ASCII 32..127, bit5=leftmost.
inline const unsigned char* findGlyph(char c) {
    int idx = static_cast<unsigned char>(c) - 32;
    if (idx < 0) idx = 0;
    if (idx > 95) idx = 95;
    return assets::kDinobyte[idx];
}

// Format a duration (seconds) as MM:SS.
inline juce::String mmss(double sec) {
    int total = static_cast<int>(sec);
    if (total < 0) total = 0;
    return juce::String::formatted("%02d:%02d", total / 60, total % 60);
}
}  // namespace

ExpanderEditor::ExpanderEditor(AudioEngine& engine, Session& session, MidiRingBuffer& midi,
                               AudioBackend& audio, MidiInputRouter& midiIn,
                               SessionRecorder& recorder)
    : engine_(engine), session_(session), midi_(midi), audio_(audio), midiIn_(midiIn),
      recorder_(recorder) {
    fb_.assign(static_cast<size_t>(kVW) * kVH, false);
    img_ = juce::Image(juce::Image::RGB, kVW, kVH, true);
    setMouseCursor(juce::MouseCursor::NormalCursor);
    setWantsKeyboardFocus(true);
    // Apply persisted visualizer selection + random queue.
    viz_.setAutoCycle(session_.vizAutoQueue);
    viz_.setCycleIntervalSec(session_.vizIntervalSec);
    if (!session_.vizQueue.empty()) viz_.setQueueIds(session_.vizQueue);
    if (!viz_.setActiveId(session_.vizId.empty() ? "gol" : session_.vizId)) viz_.setActiveId("gol");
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

void ExpanderEditor::clear() { std::fill(fb_.begin(), fb_.end(), false); }

void ExpanderEditor::px(int x, int y) {
    if (x < 0 || y < 0 || x >= kVW || y >= kVH) return;
    fb_[static_cast<size_t>(y) * kVW + static_cast<size_t>(x)] = true;
}
void ExpanderEditor::rect(int x, int y, int w, int h) {
    hline(x, y, w); hline(x, y + h - 1, w); vline(x, y, h); vline(x + w - 1, y, h);
}
void ExpanderEditor::hline(int x, int y, int w) { for (int i = 0; i < w; ++i) px(x + i, y); }
void ExpanderEditor::vline(int x, int y, int h) { for (int i = 0; i < h; ++i) px(x, y + i); }

void ExpanderEditor::bar(int x, int y, int w, int h, float value01) {
    value01 = std::clamp(value01, 0.0f, 1.0f);
    chamfer(x, y, w, h);
    dither(x + 1, y + 1, w - 2, h - 2, 25);  // subtle 25% track
    const int fill = static_cast<int>(value01 * (w - 2));
    for (int i = 0; i < fill; ++i) { hline(x + 1 + i, y + 1, 1); vline(x + 1 + i, y + 1, h - 2); }
}

void ExpanderEditor::chamfer(int x, int y, int w, int h) {
    // 1px-clipped corners (rounded 1-bit frame).
    hline(x + 1, y, w - 2); hline(x + 1, y + h - 1, w - 2);
    vline(x, y + 1, h - 2); vline(x + w - 1, y + 1, h - 2);
    px(x, y); px(x + w - 1, y); px(x, y + h - 1); px(x + w - 1, y + h - 1);
}

void ExpanderEditor::dither(int x, int y, int w, int h, int level) {
    static const int kBayer[4][4] = {
        {0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}
    };
    const int thr = (level == 50) ? 8 : 4;  // 50% or 25%
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx)
            if (kBayer[yy & 3][xx & 3] < thr) px(xx, yy);
}

void ExpanderEditor::shadow(int x, int y, int w, int h) {
    // 2px offset dithered drop-shadow behind modals.
    dither(x + 2, y + 2, w, h, 50);
}

void ExpanderEditor::clearBox(int x, int y, int w, int h) {
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx)
            if (xx >= 0 && xx < kVW && yy >= 0 && yy < kVH)
                fb_[static_cast<size_t>(yy) * kVW + static_cast<size_t>(xx)] = false;
}

void ExpanderEditor::icon(int x, int y, const unsigned char* d) {
    for (int r = 0; r < 16; ++r) {
        const unsigned char b0 = d[r * 2], b1 = d[r * 2 + 1];
        for (int gx = 0; gx < 16; ++gx)
            if (gx < 8 ? (b0 & (1 << (7 - gx))) : (b1 & (1 << (15 - gx))))
                px(x + gx, y + r);
    }
}

void ExpanderEditor::text(int x, int y, const juce::String& s, int scale) {
    int cx = x;
    for (int i = 0; i < s.length(); ++i) {
        const unsigned char* g = findGlyph(s[i]);
        for (int r = 0; r < 8; ++r)
            for (int cbit = 0; cbit < 6; ++cbit)
                if (g[r] & (1 << (5 - cbit)))
                    for (int sy = 0; sy < scale; ++sy)
                        for (int sx = 0; sx < scale; ++sx)
                            px(cx + cbit * scale + sx, y + r * scale + sy);
        cx += 6 * scale;
    }
}

// Draw text by clearing pixels (dark cutout) -- used on inverted/filled boxes.
void ExpanderEditor::textInv(int x, int y, const juce::String& s, int scale) {
    int cx = x;
    for (int i = 0; i < s.length(); ++i) {
        const unsigned char* g = findGlyph(s[i]);
        for (int r = 0; r < 8; ++r)
            for (int cbit = 0; cbit < 6; ++cbit)
                if (g[r] & (1 << (5 - cbit)))
                    for (int sy = 0; sy < scale; ++sy)
                        for (int sx = 0; sx < scale; ++sx) {
                            const int xx = cx + cbit * scale + sx;
                            const int yy = y + r * scale + sy;
                            if (xx >= 0 && yy >= 0 && xx < kVW && yy < kVH)
                                fb_[static_cast<size_t>(yy) * kVW + static_cast<size_t>(xx)] = false;
                        }
        cx += 6 * scale;
    }
}

int ExpanderEditor::vx(int windowX) const {
    if (destW_ <= 0) return 0;
    return (windowX - ox_) * kVW / destW_;
}
int ExpanderEditor::vy(int windowY) const {
    if (destH_ <= 0) return 0;
    return (windowY - oy_) * kVH / destH_;
}

void ExpanderEditor::addHit(int x, int y, int w, int h, int action, int arg) {
    hits_.push_back({x, y, w, h, action, arg});
}

void ExpanderEditor::handleHit(int action, int arg) {
    switch (action) {
        case H_CH: selectedChannel_ = arg; selectedTrack_ = arg; engine_.setFocusTrack(selectedTrack_); lastFlwChannel_ = -1; break;
        case H_RX: midiRx_ = (midiRx_ + 1) % 17; engine_.setMidiRx(midiRx_); break;  // 0..16
        case H_TAB: tab_ = arg; engine_.setActiveTab(uiTabToEngineTab(tab_)); break;
        case H_TRACK: selectedTrack_ = arg; engine_.setFocusTrack(selectedTrack_); break;
        case H_TRACKSELECT: selectedChannel_ = arg; selectedTrack_ = arg; engine_.setFocusTrack(selectedTrack_); tracksFocus_ = arg; tab_ = 1; engine_.setActiveTab(0); break;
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
            if (strataUserCursor_ >= 0 && strataUserCursor_ < (int)strataUserFiles_.size()) {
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
            if (strataUserCursor_ >= 0 && strataUserCursor_ < (int)strataUserFiles_.size()) {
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
        default: break;
    }
    repaint();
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
    if (masterPage_ == 1) engine_.setMasterScSource(1);  // demo: SCS = TRK1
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

void ExpanderEditor::refreshPresetList() {
    presetList_.clear();
    Module* m = engine_.module(selectedChannel_);
    if (m) presetList_ = PresetStore::list(m->id());
    const int n = static_cast<int>(presetList_.size());
    presetIndex_ = std::clamp(presetIndex_, 0, std::max(0, n - 1));
}

void ExpanderEditor::openPresetBrowser() {
    Module* m = engine_.module(selectedChannel_);
    if (!m) return;
    PresetStore::seedFactory(m->id());
    presetBrowser_ = true;
    presetMode_ = 0;
    presetIndex_ = 0;
    refreshPresetList();
    repaint();
}

void ExpanderEditor::closePresetBrowser() {
    presetBrowser_ = false;
    presetMode_ = 0;
    repaint();
}

void ExpanderEditor::loadPresetAt(int index) {
    Module* m = engine_.module(selectedChannel_);
    if (!m || index < 0 || index >= static_cast<int>(presetList_.size())) return;
    PresetData pd;
    if (!PresetStore::load(m->id(), presetList_[static_cast<size_t>(index)], pd)) return;
    for (int i = 0; i < 16; ++i) {
        engine_.setChannelParam(selectedChannel_, i, pd.params[static_cast<size_t>(i)]);
        engine_.setParamMirror(selectedChannel_, i, pd.params[static_cast<size_t>(i)]);
        session_.channelParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(i)] = pd.params[static_cast<size_t>(i)];
    }
    if (pd.hasArp && m->supportsArp())
        for (int i = 0; i < 8; ++i) {
            engine_.setChannelArpParam(selectedChannel_, i, pd.arp[static_cast<size_t>(i)]);
            engine_.setArpMirror(selectedChannel_, i, static_cast<float>(pd.arp[static_cast<size_t>(i)]));
            session_.channelArp[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(i)] =
                pd.arp[static_cast<size_t>(i)];
        }
    if (pd.hasConfig && m->numConfigParams() > 0)
        for (int i = 0; i < 8; ++i) {
            engine_.setChannelConfigParam(selectedChannel_, i, pd.configParams[static_cast<size_t>(i)]);
            engine_.setConfigMirror(selectedChannel_, i, static_cast<float>(pd.configParams[static_cast<size_t>(i)]));
            session_.channelConfigParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(i)] =
                pd.configParams[static_cast<size_t>(i)];
        }
    closePresetBrowser();
}

void ExpanderEditor::savePresetNamed() {
    Module* m = engine_.module(selectedChannel_);
    if (!m) return;
    PresetData pd;
    pd.moduleId = m->id();
    pd.name = presetName_.isEmpty() ? "PATCH-01" : presetName_.toStdString();
    pd.hasArp = m->supportsArp();
    pd.hasConfig = m->numConfigParams() > 0;
    for (int i = 0; i < 16; ++i) {
        float v = engine_.paramMirror(selectedChannel_, i);
        if (v < 0.0f) v = static_cast<float>(session_.channelParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(i)]);
        pd.params[static_cast<size_t>(i)] = v;
    }
    if (pd.hasArp)
        for (int i = 0; i < 8; ++i) {
            float v = engine_.arpMirror(selectedChannel_, i);
            if (v < 0.0f) v = 0.0f;
            pd.arp[static_cast<size_t>(i)] = v;
        }
    if (pd.hasConfig)
        for (int i = 0; i < 8; ++i) {
            float v = engine_.configMirror(selectedChannel_, i);
            if (v < 0.0f) v = static_cast<float>(session_.channelConfigParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(i)]);
            pd.configParams[static_cast<size_t>(i)] = v;
        }
    PresetStore::save(pd);
    presetMode_ = 0;
    refreshPresetList();
    repaint();
}

void ExpanderEditor::deletePresetAt(int index) {
    Module* m = engine_.module(selectedChannel_);
    if (!m || index < 0 || index >= static_cast<int>(presetList_.size())) return;
    PresetStore::remove(m->id(), presetList_[static_cast<size_t>(index)]);
    refreshPresetList();
    repaint();
}

void ExpanderEditor::drawPalModal() {
    auto P = [&](int x, int y, bool on) { if (x>=0&&y>=0&&x<kVW&&y<kVH) fb_[(size_t)y*kVW+x]=on; };
    auto R = [&](int x, int y, int w, int h, bool on) { for (int j=0;j<h;++j) for (int i=0;i<w;++i) P(x+i,y+j,on); };
    auto T = [&](int x, int y, const juce::String& str, bool on) {
        int cx=x;
        for (int i=0;i<str.length();++i){ const unsigned char* g=findGlyph(str[i]); for (int r=0;r<8;++r) for (int cb=0;cb<6;++cb) if (g[r]&(1<<(5-cb))) P(cx+cb,y+r,on); cx+=6; }
    };
    const int bx=20, by=42, bw=440, bh=276;
    shadow(bx,by,bw,bh);
    chamfer(bx,by,bw,bh);
    clearBox(bx+1,by+1,bw-2,bh-2);
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0); // swallow
    T(bx+9,by+8,"PALETTE",true);
    T(bx+9,by+18,"ESC:CLOSE  SWAP:BG<->FG",true);
    // preset selector
    T(bx+10,by+36,"<",true);
    juce::String name = (session_.palette>=16) ? "16:CUSTOM" : juce::String(session_.palette);
    T(bx+24,by+36,name,true);
    T(bx+120,by+36,">",true);
    addHit(bx+6,by+32,20,20,H_PAL,-2);
    addHit(bx+110,by+32,20,20,H_PAL,-3);
    // BG/FG hex boxes
    T(bx+10,by+56, "BG " + juce::String(session_.customBg.c_str()), editingHexTarget_==1);
    T(bx+10,by+66, "FG " + juce::String(session_.customFg.c_str()), editingHexTarget_==2);
    addHit(bx+6,by+52,120,12,H_PAL,-5);
    addHit(bx+6,by+62,120,12,H_PAL,-6);
    // parse customBg/customFg
    auto parseHex=[&](const std::string& s){ if (s.size()<7) return juce::Colour(0); return juce::Colour::fromString(juce::String(s)); };
    juce::Colour cbg=parseHex(session_.customBg), cfg=parseHex(session_.customFg);
    int bg[3]={cbg.getRed(),cbg.getGreen(),cbg.getBlue()};
    int fg[3]={cfg.getRed(),cfg.getGreen(),cfg.getBlue()};
    const char* labels[6]={"BG R","BG G","BG B","FG R","FG G","FG B"};
    int* vals[6]={&bg[0],&bg[1],&bg[2],&fg[0],&fg[1],&fg[2]};
    for (int i=0;i<6;++i) {
        const int ry=by+80+i*22;
        T(bx+10,ry,labels[i],true);
        const int sx=bx+60, sw=160, sy=ry+2, sh=10;
        // track bar (bordered)
        R(sx,sy,sw,sh,false);
        // fill
        int fillW = (*vals[i])*sw/255;
        R(sx,sy,fillW,sh,true);
        T(sx+sw+6,ry,juce::String(*vals[i]),true);
        addHit(sx,sy,sw,sh,H_PAL,i);
    }
    // swap/close
    T(bx+10,by+bh-20,"[SWAP]",true);
    T(bx+80,by+bh-20,"[CLOSE]",true);
    addHit(bx+6,by+bh-24,60,20,H_PAL,-4);
    addHit(bx+76,by+bh-24,60,20,H_PAL,-1);
}

void ExpanderEditor::drawOptModal() {
    auto P = [&](int x, int y, bool on) {
        if (x >= 0 && y >= 0 && x < kVW && y < kVH) fb_[static_cast<size_t>(y) * kVW + x] = on;
    };
    auto R = [&](int x, int y, int w, int h, bool on) {
        for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) P(x + i, y + j, on);
    };
    auto T = [&](int x, int y, const juce::String& s, bool on) {
        int cx = x;
        for (int i = 0; i < s.length(); ++i) {
            const unsigned char* g = findGlyph(s[i]);
            for (int r = 0; r < 8; ++r) for (int cb = 0; cb < 6; ++cb)
                if (g[r] & (1 << (5 - cb))) P(cx + cb, y + r, on);
            cx += 6;
        }
    };
    const int bx = 8, by = 14, bw = 464, bh = 320;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    clearBox(bx + 1, by + 1, bw - 2, bh - 2);
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0); // swallow
    T(bx + 9, by + 8, "OPTIONS", true);
    T(bx + 9, by + 18, "SPC/ENT:TOGGLE  ESC:CLOSE", true);
    static const char* rows[9] = {"LFO CC LOCK", "CC PICKUP", "CC FOCUS", "CC BANK", "USB AUDIO", "AUTO FOLLOW", "REC DIR", "WT DIR", "GUI COLORS"};
    static const char* hints[9] = {"LOCK LFO TARGET FROM CC", "SOFT TAKEOVER VS DIRECT", "FOLLOW TAB VS SYNTH LOCK", "CC 70-85 VS CC 16-31", "SEND MIX TO OVERWITCH", "FOLLOW LAST MIDI CH", "RECORDINGS DIRECTORY", "WAVETABLES DIRECTORY", "OPEN PALETTE EDITOR"};
    for (int i = 0; i < 9; ++i) {
        const int ry = by + 36 + i * 24;
        const bool sel = (i == optCursor_);
        if (sel) R(bx + 6, ry - 2, bw - 12, 20, true);
        juce::String val;
        switch (i) {
            case 0: val = engine_.lfoCcLock() ? "ON" : "OFF"; break;
            case 1: val = engine_.ccPickup() ? "PKP+" : "PKP-"; break;
            case 2: val = ccFocusScreen_ ? "CC:SCRN" : "CC:SYNT"; break;
            case 3: val = session_.ccBank == 0 ? "CC16" : "CC70"; break;
            case 4: val = usbSend_ ? "USB+" : "USB-"; break;
            case 5: val = flw_ ? "FLW+" : "FLW-"; break;
            case 6: val = session_.recordingsDir.empty() ? "DEFAULT" : juce::String(session_.recordingsDir).substring(session_.recordingsDir.length()-12); break;
            case 7: val = session_.wavetablesDir.empty() ? "DEFAULT" : juce::String(session_.wavetablesDir).substring(session_.wavetablesDir.length()-12); break;
            case 8: val = (session_.palette>=16) ? "CUSTOM" : juce::String(session_.palette); break;
            default: val = ""; break;
        }
        T(bx + 10, ry, rows[i], !sel);
        juce::String v = val; if (v.length() > 12) v = v.substring(v.length() - 12);
        T(bx + 118, ry, v, !sel);
        if (i == 6 || i == 7) {
            T(bx + 206, ry, "[PICK]", !sel);
            T(bx + 252, ry, "[RST]", !sel);
            T(bx + 294, ry, (i == 6 ? "REC PATH" : "WT PATH"), !sel);
        } else {
            T(bx + 206, ry, hints[i], !sel);
        }
        addHit(bx + 6, ry - 2, bw - 12, 20, H_OPT, i);
        if (i == 6 || i == 7) addHit(bx + bw - 50, ry - 2, 40, 20, H_OPT, i + 100);
    }
    const int fy = by + bh - 22;
    R(bx + 6, fy, bw - 12, 16, true);
    T(bx + 10, fy + 4, "[CLOSE]", false);
    addHit(bx + 6, fy, bw - 12, 16, H_OPT, -1);
}

void ExpanderEditor::drawVizModal() {
    auto P = [&](int x, int y, bool on) {
        if (x >= 0 && y >= 0 && x < kVW && y < kVH) fb_[static_cast<size_t>(y) * kVW + x] = on;
    };
    auto R = [&](int x, int y, int w, int h, bool on) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) P(x + i, y + j, on);
    };
    auto T = [&](int x, int y, const juce::String& s, bool on) {
        int cx = x;
        for (int i = 0; i < s.length(); ++i) {
            const unsigned char* g = findGlyph(s[i]);
            for (int r = 0; r < 8; ++r)
                for (int cb = 0; cb < 6; ++cb)
                    if (g[r] & (1 << (5 - cb))) P(cx + cb, y + r, on);
            cx += 6;
        }
    };
    const int bx = 30, by = 38, bw = 420, bh = 298;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    clearBox(bx + 1, by + 1, bw - 2, bh - 2);
    T(bx + 9, by + 8, "VIZ BROWSER", true);
    T(bx + bw - 150, by + 8, "SPC:Q ENT:SEL ESC:CLS", true);

    auto& reg = VizRegistry::instance();
    const int n = reg.count();
    const int rows = 9;
    if (n > 0) vizCursor_ = std::clamp(vizCursor_, 0, n - 1);
    const int maxScroll = std::max(0, n - rows);
    int scroll = std::clamp(vizCursor_ - rows / 2, 0, maxScroll);
    for (int r = 0; r < rows; ++r) {
        const int idx = scroll + r;
        if (idx >= n) break;
        const auto& e = reg.entry(idx);
        const int ry = by + 26 + r * 18;
        const bool sel = (idx == vizCursor_);
        const bool inq = viz_.isInQueue(e.id);
        if (sel) R(bx + 6, ry - 2, bw - 12, 16, true);
        T(bx + 9, ry, juce::String(inq ? "[x] " : "[ ] ") + e.name, !sel);
        T(bx + 120, ry, e.description, !sel);
        addHit(bx + 6, ry - 2, 64, 16, H_VIZ_Q_TOGGLE, idx);
        addHit(bx + 70, ry - 2, bw - 76, 16, H_VIZ_SELECT, idx);
    }
    // Scroll indicators.
    if (scroll > 0) T(bx + bw - 20, by + 26, "^", true);
    if (scroll + rows < n) T(bx + bw - 20, by + bh - 40, "v", true);

    // Footer: filled bright bar with dark cutout text + hint line above.
    const int fy = by + bh - 24;
    R(bx + 6, fy, bw - 12, 18, true);
    T(bx + 10, fy + 5,
      juce::String("QUEUE:") + (viz_.autoCycle() ? "ON" : "OFF") + "  INT:" +
          juce::String(viz_.cycleIntervalSec()) + "s",
      false);
    T(bx + 190, fy + 5, "[ALL]", false);
    T(bx + 250, fy + 5, "[NONE]", false);
    T(bx + bw - 70, fy + 5, "[CLOSE]", false);
    addHit(bx + 6, fy, bw - 12, 18, H_VIZ_CLOSE, 0);
    addHit(bx + 186, fy, 60, 18, H_VIZ_ALL, 0);
    addHit(bx + 246, fy, 66, 18, H_VIZ_NONE, 0);
}

void ExpanderEditor::drawPresetBrowser() {
    auto P = [&](int x, int y, bool on) {
        if (x >= 0 && x < kVW && y >= 0 && y < kVH) fb_[static_cast<size_t>(y) * kVW + static_cast<size_t>(x)] = on;
    };
    auto R = [&](int x, int y, int w, int h, bool on) {
        for (int yy = y; yy < y + h; ++yy)
            for (int xx = x; xx < x + w; ++xx) P(xx, yy, on);
    };
    auto T = [&](int x, int y, const juce::String& s, bool on) {
        int cx = x;
        for (int i = 0; i < s.length(); ++i) {
            const unsigned char* g = findGlyph(s[i]);
            for (int r = 0; r < 8; ++r)
                for (int cbit = 0; cbit < 6; ++cbit)
                        if (g[r] & (1 << (5 - cbit))) P(cx + cbit, y + r, on);
            cx += 6;
        }
    };
    const int bx = 60, by = 45, bw = 360, bh = 270;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    R(bx + 1, by + 1, bw - 2, bh - 2, false);
    Module* m = engine_.module(selectedChannel_);
    T(bx + 6, by + 6, presetMode_ == 1 ? "SAVE PRESET" : ("PRESETS: " + juce::String(m ? m->id() : "?")), true);
    if (presetMode_ == 1) {
        T(bx + 6, by + 22, "NAME:", true);
        T(bx + 34, by + 22, presetName_.isEmpty() ? "_" : presetName_, true);
        T(bx + 6, by + 40, "ENTER=SAVE  ESC=CANCEL", true);
    } else {
        const int n = static_cast<int>(presetList_.size());
        if (n == 0) {
            T(bx + 6, by + 22, "(no presets)", true);
        } else {
            const int maxShow = 9;
            const int start = std::clamp(presetIndex_ - maxShow / 2, 0, std::max(0, n - maxShow));
            for (int r = 0; r < maxShow && start + r < n; ++r) {
                const int idx = start + r;
                const int ly = by + 20 + r * 12;
                if (idx == presetIndex_) {
                    R(bx + 4, ly - 1, bw - 8, 11, true);          // inverted highlight bar
                    T(bx + 8, ly, presetList_[static_cast<size_t>(idx)], false);
                    addHit(bx + 4, ly - 1, bw - 8, 11, H_PRSLOAD, idx);
                } else {
                    T(bx + 8, ly, presetList_[static_cast<size_t>(idx)], true);
                    addHit(bx + 4, ly - 1, bw - 8, 11, H_PRSLOAD, idx);
                }
            }
        }
        T(bx + 6, by + bh - 14, "UP/DN ENTER=LOAD S=SAVE DEL ESC", true);
        T(bx + bw - 92, by + 6, "[SAVE]", true); addHit(bx + bw - 92, by + 4, 40, 9, H_PRSSAVE, 0);
        T(bx + bw - 46, by + 6, "[DEL]", true);  addHit(bx + bw - 46, by + 4, 30, 9, H_PRSDEL, 0);
    }
}

void ExpanderEditor::refreshIoLists() {
    ioAudio_.clear();
    for (const auto& n : audio_.outputDevices()) ioAudio_.push_back(n);
    if (ioAudio_.empty()) ioAudio_.push_back("(default)");
    ioMidi_.clear();
    ioMidi_.push_back({"AUTO (DIGITAKT)", juce::String()});
    ioMidi_.push_back({"ALL MIDI INPUTS", juce::String("ALL")});
    for (const auto& d : MidiInputRouter::availableDevices())
        ioMidi_.push_back({d.name, d.identifier});
    ioIndex_ = 0;
}

void ExpanderEditor::openIoModal() {
    ioModal_ = true;
    ioSection_ = 0;
    refreshIoLists();
    repaint();
}

void ExpanderEditor::closeIoModal() {
    ioModal_ = false;
    repaint();
}

void ExpanderEditor::applyIoSelection() {
    // Changing the audio device can restart the stream / change sample rate;
    // stop any active recording first so the WAV stays valid.
    if (ioSection_ == 0 && recorder_.isRecording()) recorder_.stop();
    if (ioSection_ == 0) {
        if (ioIndex_ >= 0 && ioIndex_ < static_cast<int>(ioAudio_.size())) {
            audio_.setOutputDevice(ioAudio_[static_cast<size_t>(ioIndex_)]);
            session_.audioDevice = ioAudio_[static_cast<size_t>(ioIndex_)];
        }
    } else {
        if (ioIndex_ >= 0 && ioIndex_ < static_cast<int>(ioMidi_.size())) {
            const auto& p = ioMidi_[static_cast<size_t>(ioIndex_)];
            midiIn_.selectDevice(p.second.toStdString());
            session_.midiDevice = p.second.toStdString();
        }
    }
    closeIoModal();
}

void ExpanderEditor::drawIoModal() {
    auto P = [&](int x, int y, bool on) {
        if (x >= 0 && x < kVW && y >= 0 && y < kVH) fb_[static_cast<size_t>(y) * kVW + static_cast<size_t>(x)] = on;
    };
    auto R = [&](int x, int y, int w, int h, bool on) {
        for (int yy = y; yy < y + h; ++yy)
            for (int xx = x; xx < x + w; ++xx) P(xx, yy, on);
    };
    auto T = [&](int x, int y, const juce::String& s, bool on) {
        int cx = x;
        for (int i = 0; i < s.length(); ++i) {
            const unsigned char* g = findGlyph(s[i]);
            for (int r = 0; r < 8; ++r)
                for (int cbit = 0; cbit < 6; ++cbit)
                        if (g[r] & (1 << (5 - cbit))) P(cx + cbit, y + r, on);
            cx += 6;
        }
    };
    const int bx = 60, by = 45, bw = 360, bh = 270;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    R(bx + 1, by + 1, bw - 2, bh - 2, false);
    T(bx + 9, by + 9, ioSection_ == 0 ? "AUDIO OUTPUT" : "MIDI INPUT", true);
    const int n = (ioSection_ == 0) ? static_cast<int>(ioAudio_.size())
                                    : static_cast<int>(ioMidi_.size());
    const int maxShow = 9;
    const int start = std::clamp(ioIndex_ - maxShow / 2, 0, std::max(0, n - maxShow));
    for (int r = 0; r < maxShow && start + r < n; ++r) {
        const int idx = start + r;
        const int ly = by + 20 + r * 12;
        juce::String label = (ioSection_ == 0) ? juce::String(ioAudio_[static_cast<size_t>(idx)])
                                               : ioMidi_[static_cast<size_t>(idx)].first;
        if (idx == ioIndex_) {
            R(bx + 4, ly - 1, bw - 8, 11, true);
            T(bx + 8, ly, label, false);
        } else {
            T(bx + 8, ly, label, true);
        }
        addHit(bx + 4, ly - 1, bw - 8, 11, H_IOLOAD, idx);
    }
    T(bx + 6, by + bh - 14, "L/R SECTION  UP/DN  ENTER  ESC", true);
}

void ExpanderEditor::drawMapModal() {
    auto P = [&](int x, int y, bool on) {
        if (x >= 0 && x < kVW && y >= 0 && y < kVH) fb_[static_cast<size_t>(y) * kVW + static_cast<size_t>(x)] = on;
    };
    auto R = [&](int x, int y, int w, int h, bool on) {
        for (int yy = y; yy < y + h; ++yy)
            for (int xx = x; xx < x + w; ++xx) P(xx, yy, on);
    };
    auto T = [&](int x, int y, const juce::String& s, bool on) {
        int cx = x;
        for (int i = 0; i < s.length(); ++i) {
            const unsigned char* g = findGlyph(s[i]);
            for (int r = 0; r < 8; ++r)
                for (int cb = 0; cb < 6; ++cb)
                    if (g[r] & (1 << (5 - cb))) P(cx + cb, y + r, on);
            cx += 6;
        }
    };
    const int bx = 60, by = 45, bw = 360, bh = 270;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    R(bx + 1, by + 1, bw - 2, bh - 2, false);
    const Module* m = engine_.module(selectedChannel_);
    T(bx + 9, by + 9, mapLearn_ ? "LEARN: TURN A KNOB" : ("MAP: " + juce::String(m ? m->id() : "?")), true);
    for (int i = 0; i < 16; ++i) {
        const int col = i / 8, row = i % 8;
        const int lx = bx + 9 + col * 174;
        const int ly = by + 26 + row * 22;
        int cc = engine_.slotCc(selectedChannel_, i);
        if (cc < 0) cc = ccForSlot(session_.ccBank, i);
        const int mChoice = currentMachineChoice();
        const bool mdSlot = (m && m->machineChoiceParamIndex() >= 0);
        const bool active = !(mdSlot && !m->isParamSlotActive(i, mChoice));
        const juce::String nm = !active ? juce::String("---")
                                        : mdSlot ? juce::String(m->dynamicParamName(i, mChoice))
                                        : (m && i < m->numParams()) ? juce::String(m->params()[i].name)
                                        : juce::String("----");
        const juce::String line = "CC" + juce::String(cc) + " " + nm;
        if (i == mapIndex_) { R(lx - 2, ly - 2, 168, 14, true); T(lx, ly, line, false); }
        else T(lx, ly, line, true);
    }
    T(bx + 9, by + bh - 14, mapLearn_ ? "TURN KNOB TO BIND  ESC" : "UP/DN SLOT  SPACE LEARN  ESC", true);
}

void ExpanderEditor::drawWidget(WidgetHint hint, int x, int y, int w, int h, float v, int paramIndex) {
    v = std::clamp(v, 0.0f, 1.0f);
    const int cx = x + w / 2;
    const int cy = y + h / 2;
    switch (hint) {
        case WidgetHint::Choice: {
            // boxed discrete label: 4 clean cells, active one inverted (no stray pips)
            rect(x, y, w, h);
            const int cells = 4;
            const int cw = (w - 2) / cells;
            const int sel = std::min(cells - 1, static_cast<int>(v * cells));
            for (int i = 1; i < cells; ++i) vline(x + 1 + i * cw, y + 1, h - 2);
            rect(x + 2 + sel * cw, y + 2, cw - 2, h - 4);
            break;
        }
        case WidgetHint::Dial: {
            // crisp 1-bit rotary dial: pixel circle + rotating needle + min/mid/max ticks
            const int r = std::min(w, h) / 2 - 2;
            int dx = r, dy = 0, err = 1 - r;
            while (dx >= dy) {
                px(cx + dx, cy + dy); px(cx + dy, cy + dx);
                px(cx - dy, cy + dx); px(cx - dx, cy + dy);
                px(cx - dx, cy - dy); px(cx - dy, cy - dx);
                px(cx + dy, cy - dx); px(cx + dx, cy - dy);
                ++dy;
                if (err < 0) err += 2 * dy + 1;
                else { --dx; err += 2 * (dy - dx) + 1; }
            }
            // ticks at min (7:30), mid (12:00), max (4:30)
            const double tickAngles[3] = {-225.0, -90.0, 45.0};
            for (double deg : tickAngles) {
                const double a = deg * M_PI / 180.0;
                px(cx + static_cast<int>((r + 1) * std::cos(a)), cy + static_cast<int>((r + 1) * std::sin(a)));
            }
            // needle sweeps 270 deg clockwise from 7:30 (min) through 12:00 (mid) to 4:30 (max)
            const double ang = (-225.0 + v * 270.0) * M_PI / 180.0;
            const int nx = cx + static_cast<int>((r - 2) * std::cos(ang));
            const int ny = cy + static_cast<int>((r - 2) * std::sin(ang));
            int steps = std::max(1, r - 2);
            for (int i = 0; i <= steps; ++i) {
                px(cx + (nx - cx) * i / steps, cy + (ny - cy) * i / steps);
            }
            px(cx, cy);
            break;
        }
        case WidgetHint::Waveform: {
            // Crisp 2-cycle preview with vertical edges on discontinuities,
            // 4-way SINE <-> TRI <-> SAW <-> SQR blend (matches the vapoly DSP).
            rect(x, y, w, h);
            const int n = w - 2;
            const int amp = h / 2 - 3;
            auto shapeAt = [&](double t) -> double {
                const double sine = std::sin(6.283185307179586 * t);
                const double tri  = (t < 0.5) ? (4.0 * t - 1.0) : (3.0 - 4.0 * t);
                const double saw  = 2.0 * t - 1.0;
                const double sqr  = (t < 0.5) ? 1.0 : -1.0;
                if (v < 1.0 / 3.0) return sine * (1.0 - v * 3.0) + tri * (v * 3.0);
                if (v < 2.0 / 3.0) { const double f = (v - 1.0 / 3.0) * 3.0; return tri * (1.0 - f) + saw * f; }
                const double f = (v - 2.0 / 3.0) * 3.0;
                return saw * (1.0 - f) + sqr * f;
            };
            int prevY = cy - static_cast<int>(shapeAt(0.0) * amp);
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n * 2.0;  // 2 cycles
                const int xx = x + 1 + i;
                const int py = cy - static_cast<int>(shapeAt(t - std::floor(t)) * amp);
                px(xx, py);
                if (std::abs(py - prevY) > 2) vline(xx, std::min(py, prevY), std::abs(py - prevY));
                prevY = py;
            }
            break;
        }
        case WidgetHint::Waveform2: {
            rect(x, y, w, h);
            const int n = w - 2;
            const int amp = h / 2 - 3;  // 2px padding so square waves don't hug border
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n;
                const double saw = 2.0 * t - 1.0;
                const double sqr = (t < 0.5) ? 1.0 : -1.0;
                const double tri = (t < 0.5) ? (4.0 * t - 1.0) : (3.0 - 4.0 * t);
                double s;
                // smooth saw<->square crossfade
                s = saw * (1.0 - v) + sqr * v;
                (void)tri;
                const int py = cy - static_cast<int>(s * amp);
                px(x + 1 + i, py);
            }
            break;
        }
        case WidgetHint::Filter: {
            rect(x, y, w, h);
            const int n = w - 2;
            const double cutoff = 0.1 + v * 0.8;
            const double reso = 0.5 + (1.0 - v) * 4.0;  // reuse value as reso bump
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n;
                double resp;
                if (t < cutoff) resp = 1.0;
                else resp = std::exp(-(t - cutoff) * 8.0);
                // resonant bump just below cutoff
                const double d = (t - cutoff) / 0.08;
                resp += 0.5 * std::exp(-d * d) * (reso - 0.5) * 0.5;
                resp = std::clamp(resp, 0.0, 1.0);
                const int py = y + h - 2 - static_cast<int>(resp * (h - 3));
                px(x + 1 + i, py);
                for (int yy = py; yy < y + h - 1; ++yy)
                    if (((x + 1 + i) & 1) == 0 && (yy & 1) == 0) px(x + 1 + i, yy);
            }
            break;
        }
        case WidgetHint::AlgoDiagram: {
            rect(x, y, w, h);
            const int idx = choiceIndex(8, v);
            const bool four = idx >= 4;
            const int algo = idx % 4;
            const int cols = four ? 4 : 3;
            const int boxW = 18, boxH = 16, gap = 6;
            const int totalW = cols * boxW + (cols - 1) * gap;
            const int totalH = 2 * boxH + gap;
            const int sx = x + (w - totalW) / 2;
            const int sy = y + (h - totalH) / 2;
            auto tb = [&](int tx, int ty, const juce::String& str) {  // bg text
                int cx = tx;
                for (int i = 0; i < str.length(); ++i) {
                    const unsigned char* g = findGlyph(str[i]);
                    for (int r = 0; r < 8; ++r)
                        for (int cb = 0; cb < 6; ++cb)
                            if (g[r] & (1 << (5 - cb))) {
                                const int fx = cx + cb, fy = ty + r;
                                if (fx >= 0 && fx < kVW && fy >= 0 && fy < kVH)
                                    fb_[static_cast<size_t>(fy) * kVW + static_cast<size_t>(fx)] = false;
                            }
                    cx += 6;
                }
            };
            auto box = [&](int col, int row, int num, bool carrier) {
                const int bx = sx + col * (boxW + gap);
                const int by = sy + row * (boxH + gap);
                const int dx = bx + (boxW - 6) / 2;
                const int dy = by + (boxH - 8) / 2;
                if (carrier) {
                    for (int yy = by; yy < by + boxH; ++yy) hline(bx, yy, boxW);  // solid
                    tb(dx, dy, juce::String(num));
                } else {
                    rect(bx, by, boxW, boxH);
                    text(dx, dy, juce::String(num));
                }
            };
            auto line = [&](int x1, int y1, int x2, int y2) {
                if (x1 == x2) vline(x1, std::min(y1, y2), std::abs(y2 - y1));
                else hline(std::min(x1, x2), y1, std::abs(x2 - x1));
            };
            const int rowY[2] = {sy, sy + boxH + gap};
            const int colX[4] = {sx, sx+boxW+gap, sx+2*(boxW+gap), sx+3*(boxW+gap)};
            const int mid = boxH / 2;
            if (!four) {
                switch (algo) {
                    case 0: box(0,1,3,false); box(1,1,2,false); box(2,1,1,true);
                        line(colX[0]+boxW,rowY[1]+mid,colX[1],rowY[1]+mid); line(colX[1]+boxW,rowY[1]+mid,colX[2],rowY[1]+mid); break;
                    case 1: box(0,0,2,false); box(1,0,3,false); box(1,1,1,true);
                        line(colX[1]+mid,rowY[0]+boxH,colX[1]+mid,rowY[1]);
                        line(colX[0]+mid,rowY[0]+boxH,colX[0]+mid,rowY[1]+mid);
                        line(colX[0]+mid,rowY[1]+mid,colX[1],rowY[1]+mid); break;
                    case 2: box(0,0,2,false); box(0,1,1,true); box(2,1,3,true);
                        line(colX[0]+mid,rowY[0]+boxH,colX[0]+mid,rowY[1]); break;
                    default: box(0,1,1,true); box(1,1,2,true); box(2,1,3,true); break;
                }
            } else {
                switch (algo) {
                    case 0: box(0,1,4,false); box(1,1,3,false); box(2,1,2,false); box(3,1,1,true);
                        line(colX[0]+boxW,rowY[1]+mid,colX[1],rowY[1]+mid); line(colX[1]+boxW,rowY[1]+mid,colX[2],rowY[1]+mid); line(colX[2]+boxW,rowY[1]+mid,colX[3],rowY[1]+mid); break;
                    case 1: box(0,0,4,false); box(0,1,3,true); box(2,0,2,false); box(2,1,1,true);
                        line(colX[0]+mid,rowY[0]+boxH,colX[0]+mid,rowY[1]); line(colX[2]+mid,rowY[0]+boxH,colX[2]+mid,rowY[1]); break;
                    case 2: box(0,0,3,false); box(1,0,4,false); box(2,0,2,false); box(2,1,1,true);
                        line(colX[1]+boxW,rowY[0]+mid,colX[2],rowY[0]+mid);
                        line(colX[0]+mid,rowY[0]+boxH,colX[0]+mid,rowY[0]+boxH+3);
                        line(colX[0]+mid,rowY[0]+boxH+3,colX[2]+mid+3,rowY[0]+boxH+3);
                        line(colX[2]+mid+3,rowY[0]+boxH+3,colX[2]+mid+3,rowY[0]+boxH);
                        line(colX[2]+mid-3,rowY[0]+boxH,colX[2]+mid-3,rowY[1]); break;
                    default: box(0,1,1,true); box(1,1,2,true); box(2,1,3,true); box(3,1,4,true); break;
                }
            }
            break;
        }
        case WidgetHint::StackWave: {
            rect(x, y, w, h);
            const int n = w - 2;
            const int amp = h / 2 - 3;
            auto shapeAt = [&](double t) -> double {
                const double saw = 2.0 * t - 1.0;
                const double sqr = (t < 0.5) ? 1.0 : -1.0;
                const double tri = (t < 0.5) ? (4.0 * t - 1.0) : (3.0 - 4.0 * t);
                if (v < 0.5) return saw * (1.0 - v * 2.0) + sqr * (v * 2.0);
                return sqr * (1.0 - (v - 0.5) * 2.0) + tri * ((v - 0.5) * 2.0);
            };
            auto drawCycle = [&](int off, bool stipple) {
                int prevY = cy - static_cast<int>(shapeAt(0.0) * amp);
                for (int i = 0; i < n; i += (stipple ? 2 : 1)) {
                    const double t = static_cast<double>(i) / n * 2.0;  // 2 cycles
                    const int xx = x + 1 + i;
                    if (xx + off >= x + w - 1) break;
                    const int py = cy - static_cast<int>(shapeAt(t - std::floor(t)) * amp);
                    if (stipple) px(xx + off, py);
                    else {
                        px(xx, py);
                        // connect discontinuous jumps with a vertical line
                        if (std::abs(py - prevY) > 2) vline(xx, std::min(py, prevY), std::abs(py - prevY));
                    }
                    prevY = py;
                }
            };
            drawCycle(0, false);      // solid center, 2 cycles
            for (int c = 1; c <= 3; ++c) drawCycle(c * 2, true);  // stippled fanned copies
            break;
        }
        case WidgetHint::Comp: {
            rect(x, y, w, h);
            const int n = w - 2;
            // draw input==output diagonal + compressed curve above threshold
            for (int i = 0; i < n; ++i) {
                const double in = static_cast<double>(i) / (n - 1);
                const double thr = 0.2 + v * 0.6;
                double out;
                if (in <= thr) out = in;
                else out = thr + (in - thr) * 0.3;  // 3:1-ish above threshold
                const int py = y + h - 2 - static_cast<int>(out * (h - 3));
                px(x + 1 + i, py);
                for (int yy = py; yy < y + h - 1; ++yy)
                    if (((x + 1 + i) & 1) == 0 && (yy & 1) == 0) px(x + 1 + i, yy);
            }
            break;
        }
        case WidgetHint::Envelope: {
            rect(x, y, w, h);
            const int n = w - 2;
            const int atk = static_cast<int>(n * 0.2);
            const int dec = static_cast<int>(n * 0.3);
            for (int i = 0; i < n; ++i) {
                double e;
                if (i < atk) e = static_cast<double>(i) / atk;
                else if (i < atk + dec) e = 1.0 - (1.0 - v) * (i - atk) / dec;
                else e = v;
                const int py = y + h - 2 - static_cast<int>(e * (h - 3));
                px(x + 1 + i, py);
                for (int yy = py; yy < y + h - 1; ++yy)
                    if (((x + 1 + i) & 1) == 0 && (yy & 1) == 0) px(x + 1 + i, yy);
            }
            break;
        }
        case WidgetHint::Drive: {
            rect(x, y, w, h);
            const int n = w - 2;
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n * 2.0 - 1.0;
                const double drive = 1.0 + v * 6.0;
                double s = std::tanh(t * drive);
                const int py = cy - static_cast<int>(s * (h / 2 - 2));
                px(x + 1 + i, py);
            }
            break;
        }
        case WidgetHint::Bipolar: {
            rect(x, y, w, h);
            const int mid = y + h / 2;
            hline(x + 1, mid, w - 2);
            const int fill = static_cast<int>((v - 0.5) * (w - 2));
            if (fill >= 0) { hline(cx, mid - 1, fill); hline(cx, mid + 1, fill); }
            else { hline(cx + fill, mid - 1, -fill); hline(cx + fill, mid + 1, -fill); }
            px(cx, y + 1); px(cx, y + h - 2);
            break;
        }
        case WidgetHint::Level:
        default: {
            // segmented vertical bar (not a solid brick)
            rect(x, y, w, h);
            const int segs = 8;
            const int segH = (h - 2) / segs;
            const int lit = static_cast<int>(v * segs);
            for (int s = 0; s < segs; ++s) {
                if (s < lit) {
                    const int yy = y + h - 2 - (s + 1) * segH;
                    hline(x + 1, yy, w - 2);
                }
            }
            break;
        }
    }
    (void)paramIndex;
}

void ExpanderEditor::drawPdCurve(int x, int y, int w, int h, int type, double amount) {
    rect(x, y, w, h);
    const int n = w - 2;
    const int midY = y + h / 2;
    const double amp = h * 0.42;
    int prevY = midY - static_cast<int>(pdCurveSample(type, 0.0, amount) * amp);
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / n * 2.0;  // 2 complete cycles
        const int xx = x + 1 + i;
        const int py = midY - static_cast<int>(pdCurveSample(type, t, amount) * amp);
        px(xx, py);
        if (std::abs(py - prevY) > 1) vline(xx, std::min(py, prevY), std::abs(py - prevY));
        prevY = py;
    }
}

void ExpanderEditor::drawChoiceLabel(int x, int y, int w, int h, const juce::String& label) {
    rect(x, y, w, h);
    // DINOBYTE: 6px advance, 8px tall. Centre horizontally, clamp so 6+ char names never clip.
    const int tw = label.length() * 6 - 1;
    int tx = x + (w - tw) / 2;
    tx = std::max(x + 3, std::min(tx, x + w - tw - 3));
    const int ty = y + (h - 8) / 2;
    text(tx, ty, label);
    // 5x3 downward triangle cue in the bottom-right margin.
    const int bx = x + w - 8, by = y + h - 6;
    hline(bx, by, 5); hline(bx + 1, by + 1, 3); px(bx + 2, by + 2);
}

void ExpanderEditor::drawLfoWave(int x, int y, int w, int h, int wave, double phaseNorm) {
    rect(x, y, w, h);
    const int n = w - 2;
    const int amp = h / 2 - 3;
    auto val = [](double t, int wv) -> double {
        t = t - std::floor(t);
        switch (wv) {
            case 1: return std::sin(6.283185307179586 * t);
            case 2: return t < 0.5 ? 1.0 : -1.0;
            case 3: return 1.0 - 2.0 * t;            // SAW down
            case 4: return 2.0 * t - 1.0;            // RMP up
            case 5: { const double e = (std::exp(4.0 * t) - 1.0) / (std::exp(4.0) - 1.0); return e * 2.0 - 1.0; }
            case 6: { static const double r[8] = {0.2, -0.5, 0.7, -0.2, 0.5, -0.8, 0.3, 0.0}; return r[static_cast<int>(t * 8.0) & 7]; }
            default: {                                          // TRI: 0 -> +1 -> 0 -> -1 -> 0
                double p = t;  // already normalized [0,1)
                if (p < 0.25) return p * 4.0;
                if (p < 0.75) return 2.0 - p * 4.0;
                return p * 4.0 - 4.0;
            }
        }
    };
    int prevY = y + h / 2;
    const double cycles = (wave == 6) ? 4.0 : 2.0;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / n * cycles + phaseNorm;
        const int py = y + h / 2 - static_cast<int>(val(t, wave) * amp);
        px(x + 1 + i, py);
        if (std::abs(py - prevY) > 2) vline(x + 1 + i, std::min(py, prevY), std::abs(py - prevY));
        prevY = py;
    }
}

bool ExpanderEditor::tryOpenChoicePopup(int tab, int slot, int ax, int ay, int aw, int ah) {
    std::vector<juce::String> labels;
    int sel = 0;
    const int ch = selectedChannel_;
    if (tab == 0) {  // SYNTH
        const Module* m = engine_.module(ch);
        if (m == nullptr || slot < 0 || slot >= m->numParams()) return false;
        const ParamSpec& ps = m->params()[static_cast<size_t>(slot)];
        const int dc = m->dynamicChoiceCount(slot);
        if (dc == 0 && ps.hint != WidgetHint::Choice) return false;
        const int N = (dc > 0) ? dc : (ps.numChoices > 0 ? ps.numChoices : choiceCount(ps.name));
        if (N < 2) return false;
        for (int i = 0; i < N; ++i) {
            if (dc > 0) {
                const char* lab = m->dynamicChoiceLabel(slot, i);
                labels.push_back(lab != nullptr && lab[0] != '\0' ? juce::String(lab) : choiceLabel(ps, (i + 0.5f) / N));
            } else {
                labels.push_back(choiceLabel(ps, (i + 0.5f) / N));
            }
        }
        float v = engine_.paramMirror(ch, slot);
        if (v < 0.0f) v = static_cast<float>(session_.channelParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
        sel = choiceIndex(N, v);
    } else if (tab == 1) {  // ARP
        static const char* m6[6] = {"UP", "DOWN", "UP-DN", "DN-UP", "RAND", "ORDER"};
        static const char* r8[8] = {"1/1", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
        static const char* arp0[3] = {"OFF", "ON", "HOLD"};
        static const char* arp3[4] = {"1", "2", "3", "4"};
        static const char* arp6[3] = {"KEY", "FIX", "ACC"};
        const char* arr[8] = {};
        int n = 0;
        if (slot == 0) { for (int i = 0; i < 3; ++i) arr[i] = arp0[i]; n = 3; }
        else if (slot == 1) { for (int i = 0; i < 6; ++i) arr[i] = m6[i]; n = 6; }
        else if (slot == 2) { for (int i = 0; i < 8; ++i) arr[i] = r8[i]; n = 8; }
        else if (slot == 3) { for (int i = 0; i < 4; ++i) arr[i] = arp3[i]; n = 4; }
        else if (slot == 6) { for (int i = 0; i < 3; ++i) arr[i] = arp6[i]; n = 3; }
        else return false;
        for (int i = 0; i < n; ++i) labels.push_back(juce::String(arr[i]));
        float v = engine_.arpMirror(ch, slot);
        if (v < 0.0f) v = static_cast<float>(session_.channelArp[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
        sel = choiceIndex(n, v);
    } else if (tab == 2) {  // LFO
        const int sub = slot % 8;
        if (sub == 0) {  // DEST (absSlot 0 or 8)
            if (slot % 8 != 0) return false;
            static const char* tn[8] = {"GAIN", "LOW", "MID", "HIGH", "DRIVE", "DLY", "REV", "PAN"};
            const Module* m = engine_.module(ch);
            for (int d = 0; d <= 24; ++d) {
                if (d <= 0) labels.push_back("OFF");
                else if (d <= 16) { const int s = d - 1; const char* nm = (m && s < m->numParams()) ? m->params()[s].name : "?"; labels.push_back(juce::String("S:") + nm); }
                else labels.push_back(juce::String("T:") + tn[d - 17]);
            }
            sel = std::clamp(engine_.lfoTargetDest(ch, slot / 8), 0, 24);
        } else if (sub == 1) {  // WAVE
            static const char* w7[7] = {"TRI", "SIN", "SQR", "SAW", "RMP", "EXP", "RND"};
            for (int i = 0; i < 7; ++i) labels.push_back(juce::String(w7[i]));
            float v = engine_.lfoMirror(ch, slot);
            if (v < 0.0f) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
            sel = choiceIndex(7, v);
        } else if (sub == 3) {  // MULT
            static const char* m8[8] = {"FREE", "x0.25", "x0.5", "x1", "x2", "x4", "x8", "x16"};
            for (int i = 0; i < 8; ++i) labels.push_back(juce::String(m8[i]));
            float v = engine_.lfoMirror(ch, slot);
            if (v < 0.0f) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
            sel = choiceIndex(8, v);
        } else if (sub == 6) {  // MODE
            static const char* mo4[4] = {"FREE", "TRIG", "HOLD", "ONE"};
            for (int i = 0; i < 4; ++i) labels.push_back(juce::String(mo4[i]));
            float v = engine_.lfoMirror(ch, slot);
            if (v < 0.0f) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
            sel = choiceIndex(4, v);
        } else return false;
    } else if (tab == 3 && slot == 0) {  // MASTER DLYTIME
        for (int i = 0; i < 12; ++i) labels.push_back(kDelayDivisions[i].label);
        float v = engine_.masterMirror(0);
        if (v < 0.0f) v = 0.5f;
        sel = choiceIndex(12, v);
    } else if (tab == 3 && slot == 8) {  // MASTER SCS
        const int maxSide = session_.profile.activeChannels;
        auto scs = [&](int src) -> juce::String {
            if (src <= 0) return "MAIN";
            if (src <= 16) { if (src > maxSide) src = maxSide; return "TRK" + juce::String(src); }
            int c = src - 16; if (c > maxSide) c = maxSide; return "CH" + juce::String(c);
        };
        for (int s = 0; s <= 32; ++s) labels.push_back(scs(s));
        sel = std::clamp(engine_.masterScSource(), 0, 32);
    } else if (tab == 5) {  // CFG
        const Module* m = engine_.module(ch);
        if (m == nullptr || slot < 0 || slot >= m->numConfigParams()) return false;
        const ParamSpec& ps = m->configParams()[static_cast<size_t>(slot)];
        if (ps.hint != WidgetHint::Choice) return false;
        const int N = ps.numChoices > 0 ? ps.numChoices : choiceCount(ps.name);
        if (N < 2) return false;
        for (int i = 0; i < N; ++i) labels.push_back(choiceLabel(ps, (i + 0.5f) / N));
        float v = engine_.configMirror(ch, slot);
        if (v < 0.0f) v = static_cast<float>(session_.channelConfigParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
        sel = choiceIndex(N, v);
    } else if (tab == 6) {  // INSERT param choice popups (PHASER STAGES, FILTER MODE, etc.)
        const int trk = selectedTrack_;
        const int insT = engine_.trackInsertType(trk);
        auto specs = TrackInsert::paramSpecs(insT);
        if (slot < 0) {
            // Type selection: show all 7 insert types
            static const char* typeNames[7] = {"SAT", "CRSH", "FOLD", "CHORUS", "PHASER", "FLANGE", "FILTER"};
            for (int i = 0; i < 7; ++i) labels.push_back(juce::String(typeNames[i]));
            sel = insT;
        } else if (slot >= 0 && slot < 8) {
            const ParamSpec& ps = specs[static_cast<size_t>(slot)];
            if (ps.hint != WidgetHint::Choice) return false;
            const int N = ps.numChoices > 0 ? ps.numChoices : choiceCount(ps.name);
            if (N < 2) return false;
            for (int i = 0; i < N; ++i) labels.push_back(choiceLabel(ps, (i + 0.5f) / N));
            float v = engine_.insertMirror(trk, slot);
            if (v < 0.0f) v = static_cast<float>(session_.trackInsertParam[static_cast<size_t>(trk)][static_cast<size_t>(slot)]);
            sel = choiceIndex(N, v);
        } else return false;
    } else if (tab == 7) {  // TRACK selector: TRK 1..TRK <activeChannels>
        const int nTrk = std::max(1, session_.profile.activeChannels);
        for (int t = 0; t < nTrk; ++t)
            labels.push_back("TRK " + juce::String(t + 1));
        sel = selectedTrack_;
        if (sel < 0 || sel >= nTrk) sel = 0;
    } else return false;

    const int N = static_cast<int>(labels.size());
    if (N < 2) return false;
    int maxLen = 1;
    for (const auto& l : labels) maxLen = std::max(maxLen, l.length());
    const PopupLayout L = computePopupLayout(N, maxLen, ax, ay, aw, ah, kVW, kMainH);

    choicePopup_ = ChoicePopup{};
    choicePopup_.open = true;
    choicePopup_.anchorX = ax; choicePopup_.anchorY = ay; choicePopup_.anchorW = aw; choicePopup_.anchorH = ah;
    choicePopup_.numItems = N; choicePopup_.selectedIdx = sel; choicePopup_.hoverIdx = sel;
    choicePopup_.tab = tab; choicePopup_.absSlot = slot; choicePopup_.channel = (tab == 6) ? selectedTrack_ : ch;
    choicePopup_.px = L.px; choicePopup_.py = L.py; choicePopup_.pw = L.pw; choicePopup_.ph = L.ph;
    choicePopup_.cols = L.cols; choicePopup_.colW = L.colW; choicePopup_.rowH = L.rowH;
    choicePopup_.labels = std::move(labels);
    repaint();
    return true;
}

bool ExpanderEditor::tryOpenModulePopup(int ax, int ay, int aw, int ah) {
    auto ids = moduleIds();
    if (ids.empty()) return false;
    std::vector<juce::String> labels;
    labels.reserve(ids.size());
    int sel = 0;
    const Module* m = engine_.module(selectedChannel_);
    for (size_t i = 0; i < ids.size(); ++i) {
        labels.push_back(juce::String(ids[i]));
        if (m && ids[i] == m->id()) sel = static_cast<int>(i);
    }
    const int N = static_cast<int>(labels.size());
    if (N <= 0) return false;
    int maxLen = 1;
    for (const auto& l : labels) maxLen = std::max(maxLen, l.length());
    const PopupLayout L = computePopupLayout(N, maxLen, ax, ay, aw, ah, kVW, kMainH);

    choicePopup_ = ChoicePopup{};
    choicePopup_.open = true;
    choicePopup_.anchorX = ax; choicePopup_.anchorY = ay; choicePopup_.anchorW = aw; choicePopup_.anchorH = ah;
    choicePopup_.numItems = N; choicePopup_.selectedIdx = sel; choicePopup_.hoverIdx = sel;
    choicePopup_.tab = 4; choicePopup_.absSlot = 0; choicePopup_.channel = selectedChannel_;
    choicePopup_.px = L.px; choicePopup_.py = L.py; choicePopup_.pw = L.pw; choicePopup_.ph = L.ph;
    choicePopup_.cols = L.cols; choicePopup_.colW = L.colW; choicePopup_.rowH = L.rowH;
    choicePopup_.labels = std::move(labels);
    repaint();
    return true;
}

void ExpanderEditor::applyChoicePopup(int idx) {
    if (!choicePopup_.open || idx < 0 || idx >= choicePopup_.numItems) return;
    const int N = choicePopup_.numItems;
    const int ch = choicePopup_.channel;
    const int slot = choicePopup_.absSlot;
    float v = (idx + 0.5f) / N;
    switch (choicePopup_.tab) {
        case 0:  // SYNTH
            engine_.setChannelParam(ch, slot, v);
            engine_.setParamMirror(ch, slot, v);
            if (slot >= 0 && slot < 16) session_.channelParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = v;
            // Strata: choosing the trailing "USER" bank opens the user wavetable browser.
            if (slot == 0 && idx == choicePopup_.numItems - 1) {
                const Module* m = engine_.module(ch);
                if (m && std::string(m->id()) == "strata") openStrataUserModal();
            }
            break;
        case 1:  // ARP
            engine_.setChannelArpParam(ch, slot, v);
            session_.channelArp[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = v;
            break;
        case 2:  // LFO
            if (slot % 8 == 0) {  // DEST: keep 25-position mapping
                engine_.setChannelLfoParam(ch, slot, static_cast<double>(idx + 0.5) / 25.0);
                session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = static_cast<float>(idx + 0.5) / 25.0f;
            } else {  // WAVE / MULT / MODE: N-position mapping
                engine_.setChannelLfoParam(ch, slot, static_cast<double>(idx + 0.5) / static_cast<double>(N));
                session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = static_cast<float>(idx + 0.5) / static_cast<float>(N);
            }
            break;
        case 3:  // MASTER
            if (slot == 0) {
                engine_.setDelayDivision(kDelayDivisions[idx].beats);
                session_.delayDivision = kDelayDivisions[idx].beats;
            } else {
                engine_.setMasterFxParam(slot, static_cast<double>(idx) / 32.0);
            }
            break;
        case 4: {  // MODULE
            const std::string chosenId = choicePopup_.labels[static_cast<size_t>(idx)].toStdString();
            auto mod = createModule(chosenId);
            if (mod) {
                engine_.setModule(ch, std::move(mod));
                session_.channelModule[static_cast<size_t>(ch)] = chosenId;
                for (int i = 0; i < 16; ++i) {
                    const float v = engine_.paramMirror(ch, i);
                    session_.channelParam[static_cast<size_t>(ch)][static_cast<size_t>(i)] = (v < 0.0f) ? 0.5f : v;
                }
                for (int i = 0; i < 8; ++i) {
                    const float v = engine_.configMirror(ch, i);
                    session_.channelConfigParam[static_cast<size_t>(ch)][static_cast<size_t>(i)] = (v < 0.0f) ? 0.5f : v;
                }
                if (selectedChannel_ == ch && page_ >= pageCount()) page_ = pageCount() - 1;
                // Install the persisted per-user wavetable onto a newly-swapped Strata module.
                if (chosenId == "strata" && !session_.strataUserWav.empty())
                    installStrataUserLibrary(ch);
            }
            break;
        }
case 5: {  // CFG
            engine_.setChannelConfigParam(ch, slot, static_cast<double>(idx + 0.5) / N);
            engine_.setConfigMirror(ch, slot, static_cast<float>(idx + 0.5) / N);
            if (slot >= 0 && slot < 8) session_.channelConfigParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = static_cast<float>(idx + 0.5) / N;
            break;
        }
        case 6: {  // INSERT param / type selection
            const int ch = choicePopup_.channel;
            if (choicePopup_.absSlot < 0) {
                // Type selection: user picked a new insert TYPE
                engine_.setTrackInsertType(ch, idx);
                session_.trackInsertType[static_cast<size_t>(ch)] = idx;
                // Reset insert params to the musical defaults of the new type.
                auto specs = TrackInsert::paramSpecs(idx);
                for (int i = 0; i < 8; ++i) {
                    const double v = valueToNorm(specs[static_cast<size_t>(i)], specs[static_cast<size_t>(i)].def);
                    engine_.setTrackInsertParam(ch, i, v);
                    session_.trackInsertParam[static_cast<size_t>(ch)][static_cast<size_t>(i)] = v;
                }
            } else {
                const int slot = choicePopup_.absSlot;
                if (slot >= 0 && slot < 8) {
                    engine_.setTrackInsertParam(ch, slot, static_cast<double>(idx + 0.5) / static_cast<double>(N));
                    session_.trackInsertParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = static_cast<float>(idx + 0.5) / static_cast<float>(N);
                }
            }
            break;
        }
        case 7: {  // TRACK selector: jump to chosen track
            const int nTrk = std::max(1, session_.profile.activeChannels);
            if (idx >= 0 && idx < nTrk) {
                selectedTrack_ = idx;
                engine_.setFocusTrack(selectedTrack_);
            }
            break;
        }
        default: break;
    }
    choicePopup_.open = false;
    repaint();
}

void ExpanderEditor::installStrataUserLibrary(int ch) {
    if (session_.strataUserWav.empty()) return;
    Module* m = engine_.module(ch);
    auto* sm = dynamic_cast<StrataModule*>(m);
    if (!sm) return;
    sm->setLibrary(strata::makeLibraryWithUserFile(session_.strataUserWav));
}

void ExpanderEditor::openStrataUserModal() {
    strataUserModal_ = true;
    strataUserCursor_ = 0;
    strataUserScroll_ = 0;
    strataUserAuditionTicks_ = 0;
    strataUserCurrentDir_ = session_.wavetablesDir;  // reset to root wavetables dir
    refreshStrataUserFiles();
    loadStrataUserPreview(strataUserCursor_);
    repaint();
}

void ExpanderEditor::closeStrataUserModal() {
    strataUserModal_ = false;
    strataUserAuditionTicks_ = 0;
    repaint();
}

void ExpanderEditor::refreshStrataUserFiles() {
    strataUserFiles_.clear();
    strataUserIsDir_.clear();
    if (session_.wavetablesDir.empty()) return;
    namespace fs = std::filesystem;
    try {
        // Determine current browsing directory.
        std::string curDir = strataUserCurrentDir_.empty()
                                 ? session_.wavetablesDir
                                 : strataUserCurrentDir_;
        fs::path curPath(curDir);
        fs::path basePath(session_.wavetablesDir);
        bool hasParent = false;
        try {
            auto rel = fs::relative(curPath, basePath);
            if (!rel.empty() && rel.string() != ".") hasParent = true;
        } catch (...) { hasParent = false; }
        strataUserHasParent_ = hasParent;

        int count = 0;
        try {
            for (auto& e : fs::directory_iterator(curPath, fs::directory_options::skip_permission_denied)) {
                if (count >= 512) break;
                if (!e.is_regular_file() && !e.is_directory()) continue;
                auto p = e.path();
                if (e.is_directory()) {
                    strataUserFiles_.push_back(p.string());
                    strataUserIsDir_.push_back(1);
                } else {
                    auto ext = p.extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return std::tolower(c); });
                    if (ext == ".wav") {
                        strataUserFiles_.push_back(p.string());
                        strataUserIsDir_.push_back(0);
                    }
                }
                ++count;
            }
        } catch (...) { return; }
        // If curDir is inside session_.wavetablesDir, prepend ".." parent entry.
        if (hasParent) {
            strataUserFiles_.insert(strataUserFiles_.begin(), curPath.parent_path().string());
            strataUserIsDir_.insert(strataUserIsDir_.begin(), 1);
        }
        // Sort: directories first, then files, each alphabetically.
        std::vector<size_t> order(strataUserFiles_.size());
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            if (strataUserIsDir_[a] != strataUserIsDir_[b]) return strataUserIsDir_[a] > strataUserIsDir_[b];  // dirs first
            return strataUserFiles_[a] < strataUserFiles_[b];
        });
        std::vector<std::string> sortedFiles;
        std::vector<char> sortedIsDir;
        sortedFiles.reserve(order.size());
        sortedIsDir.reserve(order.size());
        for (size_t i : order) {
            sortedFiles.push_back(strataUserFiles_[i]);
            sortedIsDir.push_back(strataUserIsDir_[i]);
        }
        strataUserFiles_ = std::move(sortedFiles);
        strataUserIsDir_ = std::move(sortedIsDir);

        strataUserCursor_ = std::clamp(strataUserCursor_, 0, static_cast<int>(strataUserFiles_.size()) - 1);
        if (strataUserCursor_ < 0) strataUserCursor_ = 0;
        loadStrataUserPreview(strataUserCursor_);
    } catch (...) { return; }
}

void ExpanderEditor::loadStrataUserPreview(int fileIndex) {
    namespace fs = std::filesystem;
    strataUserPreviewData_.clear();
    strataUserPreviewFrames_ = 0;
    strataUserPreview_.clear();
    if (fileIndex < 0 || fileIndex >= (int)strataUserFiles_.size()) {
        strataUserPreview_ = "(no .wav files)";
        return;
    }
    const std::string& path = strataUserFiles_[static_cast<size_t>(fileIndex)];
    if (strataUserIsDir_[static_cast<size_t>(fileIndex)] != 0) {
        strataUserPreview_ = "(folder - press Enter to open)";
        return;
    }
    strataUserPreview_ = fs::path(path).filename().string();
    std::vector<float> samples;
    if (!strata::readWavSamples(path, samples)) {
        strataUserPreview_ += "  (unreadable)";
        return;
    }
    // Build a flattened 64x256 preview for the stacked waveform display.
    const strata::WavetableBank bank = strata::makeUserBankFromSamples(samples);
    strataUserPreviewFrames_ = 64;
    strataUserPreviewData_.resize(static_cast<size_t>(64) * 256);
    for (int f = 0; f < 64; ++f)
        for (int i = 0; i < 256; ++i)
            strataUserPreviewData_[static_cast<size_t>(f) * 256 + i] = bank.data[static_cast<size_t>(f)][static_cast<size_t>(i)];
}

void ExpanderEditor::drawChoicePopup() {
    if (!choicePopup_.open) return;
    const int px = choicePopup_.px, py = choicePopup_.py, pw = choicePopup_.pw, ph = choicePopup_.ph;
    shadow(px, py, pw, ph);
    clearBox(px + 1, py + 1, pw - 2, ph - 2);
    rect(px, py, pw, ph);
    addHit(0, 0, kVW, kVH, H_POPUP, 0);  // backdrop: click outside closes
    const int cols = choicePopup_.cols, colW = choicePopup_.colW, rowH = choicePopup_.rowH;
    const int rows = (choicePopup_.numItems + cols - 1) / cols;
    // Full grid dividers across the whole popup (every interior column and
    // row line spans ph/pw), so partial last rows (e.g. 15 items in 4 cols)
    // keep complete cell borders instead of missing/unboxed trailing cells.
    for (int c = 1; c < cols; ++c) vline(px + c * colW, py, ph);
    for (int r = 1; r < rows; ++r) hline(px, py + r * rowH, pw);
    // Clear unused trailing cells (borders come from the dividers above).
    for (int i = choicePopup_.numItems; i < rows * cols; ++i) {
        const int ix = px + (i % cols) * colW, iy = py + (i / cols) * rowH;
        clearBox(ix + 1, iy + 1, colW - 2, rowH - 2);
    }
    for (int i = 0; i < choicePopup_.numItems; ++i) {
        const int r = i / cols, c = i % cols;
        const int ix = px + c * colW, iy = py + r * rowH;
        const bool hov = (i == choicePopup_.hoverIdx) || (choicePopup_.hoverIdx < 0 && i == choicePopup_.selectedIdx);
        const bool self = (i == choicePopup_.selectedIdx);
        if (hov) {
            for (int yy = iy + 1; yy < iy + rowH - 1; ++yy) hline(ix + 1, yy, colW - 2);
            const int tw = choicePopup_.labels[i].length() * 6 - 1;
            textInv(ix + (colW - tw) / 2, iy + 2, choicePopup_.labels[i]);
        } else {
            clearBox(ix + 1, iy + 1, colW - 2, rowH - 2);
            const int tw = choicePopup_.labels[i].length() * 6 - 1;
            text(ix + (colW - tw) / 2, iy + 2, choicePopup_.labels[i]);
            if (self) { this->px(ix + 2, iy + 2); this->px(ix + 3, iy + 2); }  // crisp inner cue
        }
        addHit(ix, iy, colW, rowH, H_POPUPITEM, i);
    }
}

void ExpanderEditor::drawStrataUserModal() {
    namespace fs = std::filesystem;
    auto P = [&](int x, int y, bool on) {
        if (x >= 0 && y >= 0 && x < kVW && y < kVH) fb_[static_cast<size_t>(y) * kVW + x] = on;
    };
    auto R = [&](int x, int y, int w, int h, bool on) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) P(x + i, y + j, on);
    };
    auto T = [&](int x, int y, const juce::String& s, bool on) {
        int cx = x;
        for (int i = 0; i < s.length(); ++i) {
            const unsigned char* g = findGlyph(s[i]);
            for (int r = 0; r < 8; ++r)
                for (int cb = 0; cb < 6; ++cb)
                    if (g[r] & (1 << (5 - cb))) P(cx + cb, y + r, on);
            cx += 6;
        }
    };
    const int bx = 10, by = 16, bw = 460, bh = 300;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    clearBox(bx + 1, by + 1, bw - 2, bh - 2);
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);  // backdrop closes
    T(bx + 8, by + 6, "STRATA USER WAVETABLES", true);
    // [X] close at top-right.
    R(bx + bw - 22, by + 4, 14, 12, false);
    T(bx + bw - 18, by + 6, "X", true);
    addHit(bx + bw - 22, by + 4, 14, 12, H_STRATA_USER_CLOSE, 0);
    T(bx + 8, by + 17, "SELECT .WAV, THEN [AUDITION] OR [LOAD]", true);

    // Folder bar.
    juce::String dirLabel = session_.wavetablesDir.empty()
                                ? juce::String("NO FOLDER SET")
                                : juce::String(session_.wavetablesDir);
    if (dirLabel.length() > 44) dirLabel = dirLabel.substring(dirLabel.length() - 44);
    T(bx + 8, by + 28, juce::String("WT DIR: ") + dirLabel, true);
    R(bx + bw - 56, by + 26, 46, 12, false);
    T(bx + bw - 52, by + 28, "[DIR]", true);
    addHit(bx + bw - 56, by + 26, 46, 12, H_STRATA_USER_DIR, 0);
    hline(bx + 6, by + 41, bw - 12);

    // Column headers.
    T(bx + 8, by + 45, "FILES", true);
    T(bx + 186, by + 45, "PREVIEW", true);

    // Left pane: scrollable file list (y = 72..274).
    const int lx = bx + 8;
    const int lw = 166;
    const int ly = by + 56;
    const int lh = 202;
    R(lx, ly - 2, lw, 2, true);
    const int n = static_cast<int>(strataUserFiles_.size());
    if (n > 0) strataUserCursor_ = std::clamp(strataUserCursor_, 0, n - 1);
    const int rows = lh / 10;
    int scroll = std::clamp(strataUserScroll_, 0, std::max(0, n - rows));
    for (int r = 0; r < rows; ++r) {
        const int idx = scroll + r;
        if (idx >= n) break;
        const int ry = ly + r * 10;
        const bool sel = (idx == strataUserCursor_);
        if (sel) R(lx, ry - 1, lw, 9, true);
        juce::String name;
        if (idx == 0 && strataUserHasParent_) name = "..";
        else name = juce::String(fs::path(strataUserFiles_[static_cast<size_t>(idx)]).filename().string());
        if (strataUserIsDir_[static_cast<size_t>(idx)] != 0) name = "[" + name + "]";
        if (name.length() > 22) name = name.substring(0, 20) + "..";
        T(lx + 2, ry, name, !sel);
        addHit(lx, ry - 1, lw, 9, H_STRATA_USER_LIST, idx);
    }
    if (scroll > 0) T(lx + lw - 8, ly, "^", true);
    if (scroll + rows < n) T(lx + lw - 8, ly + lh - 10, "v", true);
    if (n == 0) T(lx + 2, ly, "(no .wav files found)", true);

    // Vertical divider.
    vline(bx + 180, by + 60, 202);

    // Right pane: preview (x = 196..462).
    const int px0 = bx + 186;
    const int py0 = by + 60;
    const int pw = bw - 186 - 10;
    const int ph = 172;  // y = 72..242
    R(px0 - 2, py0 - 2, 2, ph, true);
    // Stacked waveform preview: 8 horizontal slices of the 64 frames.
    if (strataUserPreviewFrames_ > 0 && !strataUserPreviewData_.empty()) {
        const int sliceH = ph / 9;
        const int sliceW = std::min(pw - 4, 256);
        for (int f = 0; f < 8; ++f) {
            const int fy = py0 + 2 + f * sliceH;
            double peak = 0.0;
            for (int i = 0; i < 256; ++i)
                peak = std::max(peak, static_cast<double>(std::fabs(strataUserPreviewData_[static_cast<size_t>(f) * 256 + i])));
            if (peak < 1e-6) peak = 1.0;
            int prevX = -1, prevY = 0;
            for (int i = 0; i < sliceW; ++i) {
                const double s = strataUserPreviewData_[static_cast<size_t>(f) * 256 +
                                                          static_cast<size_t>(i * 256 / sliceW)];
                const int yy = fy + sliceH / 2 + static_cast<int>(s * (sliceH / 2 - 2) / peak);
                const int xx = px0 + 2 + i;
                if (prevX >= 0) {
                    for (int sx = prevX; sx <= xx; ++sx) P(sx, prevY, true);
                    for (int sy = std::min(prevY, yy); sy <= std::max(prevY, yy); ++sy) P(xx, sy, true);
                }
                prevX = xx; prevY = yy;
            }
        }
    }
    // Selected filename + status line.
    T(px0, py0 + ph + 6,
      strataUserPreview_.empty() ? juce::String("(none)") : juce::String(strataUserPreview_.c_str()),
      true);
    T(px0, py0 + ph + 18,
      strataUserAuditionTicks_ > 0 ? juce::String("AUDITIONING (note 60) ...")
                                   : juce::String("select a file, then [AUDITION] or [LOAD]"),
      true);

    hline(bx + 6, by + 262, bw - 12);

    // Footer buttons (y = 285..301).
    const int fy = by + 269;
    R(bx + 8, fy, 80, 16, false);
    T(bx + 12, fy + 3, "[AUDITION]", true);
    addHit(bx + 8, fy, 80, 16, H_STRATA_USER_AUDITION, 0);
    R(bx + 96, fy, 54, 16, false);
    T(bx + 100, fy + 3, "[LOAD]", true);
    addHit(bx + 96, fy, 54, 16, H_STRATA_USER_LOAD, 0);
    R(bx + bw - 60, fy, 56, 16, false);
    T(bx + bw - 56, fy + 3, "[CLOSE]", true);
    addHit(bx + bw - 60, fy, 56, 16, H_STRATA_USER_CLOSE, 0);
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

void ExpanderEditor::present(juce::Graphics& g) {
    const int w = getWidth();
    const int h = getHeight();
    // Largest centered rectangle that fits, matching the virtual canvas aspect.
    destW_ = std::min(w, h * kVW / kVH);
    destH_ = destW_ * kVH / kVW;
    ox_ = (w - destW_) / 2;
    oy_ = (h - destH_) / 2;

    juce::Image::BitmapData data(img_, juce::Image::BitmapData::writeOnly);
    // 2-color OLED palettes: {bgR,bgG,bgB, fgR,fgG,fgB}. Index 15 = CUSTOM.
    static const juce::uint8 kPal[16][6] = {
        {7,13,23, 216,243,255},    // ICE
        {18,11,4, 255,184,77},     // AMBER
        {8,20,14, 158,255,200},    // MINT
        {31,36,23, 139,149,109},   // DMG
        {18,2,4, 255,51,77},       // CRIMSON
        {11,11,14, 255,230,0},     // CYBER
        {18,8,30, 226,182,255},    // VIOLET
        {26,32,44, 136,192,208},   // NORD
        {0,43,54, 147,161,161},    // SOLAR
        {29,32,33, 235,219,178},   // GRUV
        {20,0,22, 255,69,168},     // PLASMA
        {2,18,26, 69,255,214},     // DEEPSEA
        {27,21,16, 230,211,184},   // SEPIA
        {239,236,226, 26,25,22},   // PAPER
        {0,0,0, 255,255,255},      // MONO
        {10,14,20, 115,208,255},   // CUSTOM (overridden below)
    };
    int pal = session_.palette;
    if (pal < 0 || pal > 16) pal = 0;
    if (pal == 16) {
        juce::Colour cb = juce::Colour::fromString(juce::String(session_.customBg));
        juce::Colour cf = juce::Colour::fromString(juce::String(session_.customFg));
        auto luma=[&](juce::Colour c){ return 0.299f*c.getRed()+0.587f*c.getGreen()+0.114f*c.getBlue(); };
        if (cb == cf || std::fabs(luma(cb)-luma(cf)) < 24.0f) {
            session_.palette = 0; pal = 0;
            session_.customBg = "#0A0E14"; session_.customFg = "#73D0FF";
        }
    }
    if (pal > 15) pal = 15;
    juce::uint8 bgc[3] = {kPal[pal][0], kPal[pal][1], kPal[pal][2]};
    juce::uint8 fgc[3] = {kPal[pal][3], kPal[pal][4], kPal[pal][5]};
    if (session_.palette == 16) {  // CUSTOM: read hex from session
        const juce::Colour cb = juce::Colour::fromString(juce::String(session_.customBg));
        const juce::Colour cf = juce::Colour::fromString(juce::String(session_.customFg));
        bgc[0] = static_cast<juce::uint8>(cb.getRed()); bgc[1] = static_cast<juce::uint8>(cb.getGreen()); bgc[2] = static_cast<juce::uint8>(cb.getBlue());
        fgc[0] = static_cast<juce::uint8>(cf.getRed()); fgc[1] = static_cast<juce::uint8>(cf.getGreen()); fgc[2] = static_cast<juce::uint8>(cf.getBlue());
    }
    const juce::uint8* bgcP = bgc;
    const juce::uint8* fgcP = fgc;
    for (int y = 0; y < kVH; ++y) {
        juce::uint8* line = data.getLinePointer(y);
        for (int x = 0; x < kVW; ++x) {
            const juce::uint8* c = fb_[static_cast<size_t>(y) * kVW + x] ? fgc : bgc;
            line[x * data.pixelStride] = c[0];
            line[x * data.pixelStride + 1] = c[1];
            line[x * data.pixelStride + 2] = c[2];
        }
    }
    g.setColour(juce::Colours::black);
    g.fillRect(ox_, oy_, destW_, destH_);
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.drawImage(img_, ox_, oy_, destW_, destH_, 0, 0, kVW, kVH);
}

void ExpanderEditor::timerCallback() {
    noteFlash_ *= 0.7f;
    for (int i = 0; i < 16; ++i) chNoteFlash_[i] *= 0.7f;
    // Reactive CC flash decay (30 Hz tick; repaint() at the end of this
    // function redraws every tick, so a live flash animates smoothly).
    // Fresh CCs below re-set their slot to 1.0f after this decay.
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
    // Persist UI focus (tab / channel / track) for the next session.
    session_.activeTab = tab_;
    session_.selectedChannel = selectedChannel_;
    session_.selectedTrack = selectedTrack_;
    if (hotkeyCountdown_ > 0) --hotkeyCountdown_;
    // Recorder strip: blink tick + saved/stop edge detection.
    ++recTick_;
    const bool recNow = recorder_.isRecording();
    if (wasRecording_ && !recNow) recFeedback_ = 75;  // ~2.5s feedback after stop
    wasRecording_ = recNow;
    if (recFeedback_ > 0) --recFeedback_;
    // Pickup-blocked feedback: show "PKP WAIT" briefly when [PKP+] gates a CC.
    const uint32_t pb = engine_.pickupBlockedSeq();
    if (pb != lastPickupBlocked_) { lastPickupBlocked_ = pb; pkpWait_ = 15; }  // ~0.5s
    if (pkpWait_ > 0) --pkpWait_;
    const uint32_t lb = engine_.lfoLockBlockedSeq();
    if (lb != lastLfoLockBlocked_) { lastLfoLockBlocked_ = lb; lfoLockToast_ = 24; }  // ~0.8s
    if (lfoLockToast_ > 0) --lfoLockToast_;
    const bool modalOpen = choicePopup_.open || presetBrowser_ || ioModal_ || mapModal_ || vizModal_ || optModal_ || palModal_ || help_ || strataUserModal_;
    // Strata user wavetable audition indicator (~3 s at 30 Hz).
    if (strataUserAuditionTicks_ > 0) {
        --strataUserAuditionTicks_;
        if (strataUserAuditionTicks_ == 0)
            engine_.auditionNote(selectedChannel_, 60, 0, false);  // NoteOff
        repaint();
    }
    // LFO tab CC auto-page flip (channel-scoped: another channel's LFO CC
    // must never flip the page of the channel being viewed).
    const uint32_t lseq = engine_.lfoCcSeq();
    if (lseq != lastLfoCcSeq_) { lastLfoCcSeq_ = lseq; const int s = engine_.lfoCcSlot(); const int ch = engine_.lfoCcChannel(); if (ch == selectedChannel_ && s >= 0 && s < 24) ccFlashLfo_[s] = 1.0f; if (!modalOpen && tab_ == 3 && ch == selectedChannel_ && s >= 0 && s < 24) { lfoPage_ = s / 8; engine_.setActiveLfoPage(lfoPage_); } }
    // Visualizer: drain ALL pending engine taps each 30 Hz tick (bounded loop
    // so vizAudioBuf_ never overflows and PixelVisualizer receives the full
    // contiguous audio), then advance the simulation once.
    {
        VizNoteEvent notes[64];
        size_t nNotes;
        while ((nNotes = engine_.popVizNotes(notes, 64)) > 0)
            viz_.pushNotes(notes, nNotes);
        constexpr int kMaxVizFramesPerTick = 8 * 512;  // 4096 @ 48 kHz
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
    // Keep the page valid if the shown module does not support the arpeggiator.
    const int nPips = pageCount();
    if (page_ >= nPips) page_ = nPips - 1;
    engine_.setSynthPage(page_);
    // MIDI learn: bind the next incoming CC to the selected MAP slot.
    const int seenCc = engine_.lastCcNumber();
    if (seenCc != lastSeenCc_) {
        lastSeenCc_ = seenCc;
        if (mapLearn_ && seenCc >= 0) {
            engine_.setSlotCc(selectedChannel_, mapIndex_, seenCc);
            session_.customCcMap[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(mapIndex_)] = seenCc;
            mapLearn_ = false;
        }
    }
    // Page-Flip CC (69) toggles SYNTH page A/B (suppressed while any modal/popup is open).
    const unsigned int pf = engine_.pageFlipSeq();
    if (pf != lastPageFlip_) { lastPageFlip_ = pf; if (tab_ == 1 && !modalOpen) page_ ^= 1; }
    // Auto-switch SYNTH page (A/B) when a Page A/B CC lands on the shown channel.
    // Never jump out of Page C (ARP).
    const unsigned int seq = engine_.synthCcSeq();
    if (seq != lastSynthCcSeq_) {
        lastSynthCcSeq_ = seq;
        const int ch = engine_.synthCcChannel();
        const int slot = engine_.synthCcSlot();
        if (ch == selectedChannel_ && slot >= 0 && slot < 16) ccFlashSynth_[slot] = 1.0f;
        if (!modalOpen && tab_ == 1 && ch == selectedChannel_ && slot >= 0 && slot < 16)
            page_ = (slot < 8) ? 0 : 1;  // SYNTH A/B auto-switch (never on the ARP tab)
    }
    // Auto-switch MASTER page (A/B) when a MASTER CC lands while viewing MASTER.
    const unsigned int mseq = engine_.masterCcSeq();
    if (mseq != lastMasterCcSeq_) {
        lastMasterCcSeq_ = mseq;
        const int slot = engine_.masterCcSlot();
        if (slot >= 0 && slot < 16) ccFlashMaster_[slot] = 1.0f;
        if (!modalOpen && tab_ == 5 && slot >= 0 && slot < 16) masterPage_ = (slot < 8) ? 0 : 1;
    }
    // Reactive CC flash: ARP (channel-scoped, like SYNTH/LFO above).
    const unsigned int aseq = engine_.arpCcSeq();
    if (aseq != lastArpCcSeq_) {
        lastArpCcSeq_ = aseq;
        const int ch = engine_.arpCcChannel();
        const int slot = engine_.arpCcSlot();
        if (ch == selectedChannel_ && slot >= 0 && slot < 8) ccFlashArp_[slot] = 1.0f;
    }
    // Reactive CC flash: TRK FX (track-scoped). The engine records the track
    // its TRK FX branch acted on (focusTrack_); the TRK FX tab displays
    // selectedTrack_, which this editor keeps synced via setFocusTrack().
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
        if (++tick % 50 == 0) {  // ~1s at 50Hz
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
    repaint();
}

// 1-bit CC-activity highlight for one parameter cell (flash > 0.04f):
// ONLY the crisp 4 px outer corner L-brackets, 2 px outside the widget
// box -- drawCcFlash on standard 4x2 grids (widget at (x, y+12, 108x60)),
// drawCcFlashStrata on strataPageA 2x4 cells (widget at (cx, cy+10, 110x32)).
// All drawing via px/hline/vline (bounds-checked in px()).
void ExpanderEditor::drawCcFlash(float flash, int x, int y) {
    if (flash <= 0.04f) return;
    // 4 px L-brackets 2 px outside the (x, y+12, 108x60) widget box:
    // corners at (x-2, y+10) .. (x+109, y+73). x ranges 6..360 on the 4x2
    // grids, so the left bracket column stays at >= 4 (inside the canvas);
    // px()/hline()/vline() are bounds-checked regardless.
    hline(x - 2, y + 10, 4);       vline(x - 2, y + 10, 4);        // TL
    hline(x + 106, y + 10, 4);     vline(x + 109, y + 10, 4);      // TR
    hline(x - 2, y + 73, 4);       vline(x - 2, y + 70, 4);        // BL
    hline(x + 106, y + 73, 4);     vline(x + 109, y + 70, 4);      // BR
}

void ExpanderEditor::drawCcFlashStrata(float flash, int cx, int cy) {
    if (flash <= 0.04f) return;
    // 4 px L-brackets 2 px outside the (cx, cy+10, 110x32) widget box:
    // corners at (cx-2, cy+8) .. (cx+111, cy+43). cx is 6 or 122 on
    // strataPageA, so brackets stay in-canvas (and clear of the viz box
    // at x=242); px()/hline()/vline() are bounds-checked regardless.
    hline(cx - 2, cy + 8, 4);      vline(cx - 2, cy + 8, 4);       // TL
    hline(cx + 108, cy + 8, 4);    vline(cx + 111, cy + 8, 4);     // TR
    hline(cx - 2, cy + 43, 4);     vline(cx - 2, cy + 40, 4);      // BL
    hline(cx + 108, cy + 43, 4);   vline(cx + 111, cy + 40, 4);    // BR
}

bool ExpanderEditor::keyPressed(const juce::KeyPress& key) {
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

    // Choice dropdown popup captures all keys while open.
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
        return true;  // swallow other keys
    }

    // [OPT] options modal captures all keys while open.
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
        return true;  // swallow all other keys
    }

    // [VIZ] browser modal captures all keys while open.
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
        return true;  // swallow everything else
    }

    // [USER WAVETABLE] modal captures keys while open.
    if (strataUserModal_) {
        const int nf = static_cast<int>(strataUserFiles_.size());
        const int rows = 20;  // matches drawStrataUserModal lh/10 = 202/10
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
                // Dive into directory (or go up if "..").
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
            // Step up one directory level if inside a subfolder.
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

    // [MAP] modal captures keys while open.
    if (mapModal_) {
        if (kc == juce::KeyPress::escapeKey) { closeMapModal(); return true; }
        if (kc == juce::KeyPress::upKey) { mapIndex_ = (mapIndex_ + 15) % 16; repaint(); return true; }
        if (kc == juce::KeyPress::downKey) { mapIndex_ = (mapIndex_ + 1) % 16; repaint(); return true; }
        if (kc == juce::KeyPress::returnKey || kc == ' ' || kc == 'l' || kc == 'L') {
            mapLearn_ = !mapLearn_; repaint(); return true;
        }
        return true;
    }

    // [I/O] device picker modal captures all keys while open.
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

    // Preset browser modal captures all keys while open.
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

    const int n = session_.profile.activeChannels;
    const int cols = 4;
    const int rows = (n + cols - 1) / cols;
    auto setTab = [this](int t) {
        tab_ = t;
        focusLevel_ = 0;
        engine_.setActiveTab(uiTabToEngineTab(t));
    };
    auto cycleTab = [this, setTab](int d) { setTab((tab_ + d + 6) % 6); };

    // Tab quick-keys: F1-F6 (Q/E, Tab, Left/Right still cycle tabs).
    if (kc == juce::KeyPress::F1Key) { setTab(0); repaint(); return true; }
    if (kc == juce::KeyPress::F2Key) { setTab(1); repaint(); return true; }
    if (kc == juce::KeyPress::F3Key) { setTab(2); repaint(); return true; }
    if (kc == juce::KeyPress::F4Key) { setTab(3); repaint(); return true; }
    if (kc == juce::KeyPress::F5Key) { setTab(4); repaint(); return true; }
    if (kc == juce::KeyPress::F6Key) { setTab(5); repaint(); return true; }
    if (kc == 'q' || kc == 'Q') { cycleTab(-1); repaint(); return true; }
    if (kc == 'e' || kc == 'E') { cycleTab(1); repaint(); return true; }
    if (kc == juce::KeyPress::tabKey) { cycleTab(key.getModifiers().isShiftDown() ? -1 : 1); repaint(); return true; }

    // Track hotkeys 1-8; double-tap the same key toggles to the upper bank (9-16).
    // Selects track AND channel WITHOUT changing the active tab.
    if (kc >= '1' && kc <= '8') {
        const int d = kc - '1';
        if (lastHotkey_ == d && hotkeyCountdown_ > 0) trackBank_ ^= 1;
        lastHotkey_ = d;
        hotkeyCountdown_ = 12;  // ~0.4s at 30Hz timer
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
        // Tab bar focus
        if (left || right) { cycleTab(right ? 1 : -1); repaint(); return true; }
        if (down || kc == juce::KeyPress::returnKey) {
            focusLevel_ = 1; gridRow_ = 0; gridCol_ = 0; tracksFocus_ = 0;
            repaint(); return true;
        }
    } else if (focusLevel_ == 1) {
        // Grid focus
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
                // no param on tracks tab
            }
            tracksFocus_ = row * cols + col;
            if (tracksFocus_ >= n) tracksFocus_ = (tracksFocus_ + n - 1) % n;
            repaint(); return true;
        }
        int cols, rows; gridDims(cols, rows);
        if (up && gridRow_ == 0) { focusLevel_ = 0; repaint(); return true; }
        if (left) {
            if (gridCol_ == 0 && ((tab_ == 1 && page_ != 2) || tab_ == 3 || tab_ == 5)) {
                if (tab_ == 1) cyclePage(-1);
                else if (tab_ == 3) { lfoPage_ = (lfoPage_ + 2) % 3; engine_.setActiveLfoPage(lfoPage_); }
                else if (tab_ == 5) masterPage_ ^= 1;
                int c2, r2; gridDims(c2, r2);
                gridCol_ = c2 - 1;
                if (gridRow_ >= r2) gridRow_ = r2 - 1;
            } else {
                gridCol_ = (gridCol_ + cols - 1) % cols;
            }
        } else if (right) {
            if (gridCol_ == cols - 1 && ((tab_ == 1 && page_ != 2) || tab_ == 3 || tab_ == 5)) {
                if (tab_ == 1) cyclePage(1);
                else if (tab_ == 3) { lfoPage_ = (lfoPage_ + 1) % 3; engine_.setActiveLfoPage(lfoPage_); }
                else if (tab_ == 5) masterPage_ ^= 1;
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
        // focusLevel_ == 2: active parameter edit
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
        return true;  // consume all keys in edit mode
    }

    // Page toggle (when not consumed by grid nav)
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

void ExpanderEditor::paint(juce::Graphics& g) {
    clear();
    hits_.clear();
    const DeviceProfile& prof = session_.profile;
    const Module* mod = engine_.module(selectedChannel_);

    // ---- Top status bar (y 0..18) ----
    hline(0, 18, kVW);
    text(3, 3, prof.label());
    addHit(0, 0, 60, 16, H_DEVICE, 0);
    text(66, 3, audio_.active() ? "OW OK" : "OW--");
    const unsigned int nn = engine_.noteOnCount();
    const unsigned int cc = engine_.ccCount();
    if (nn != lastNoteOn_) { noteFlash_ = 1.0f; lastNoteOn_ = nn; }
    if (cc != lastCc_) lastCc_ = cc;
    text(114, 3, noteFlash_ > 0.4f ? "NOTE!" : "MIDI");
    text(158, 3, "CH" + juce::String(selectedChannel_ + 1)); addHit(156, 0, 40, 16, H_CH, 0);
    const char* mid = mod != nullptr ? mod->id() : "NONE";
    text(200, 3, "[" + juce::String(mid) + "]"); addHit(198, 0, 105, 16, H_MODULE, 0);
    text(308, 3, "PRS"); addHit(306, 0, 36, 16, H_PRS, 0);
    text(348, 3, "I/O"); addHit(346, 0, 36, 16, H_IO, 0);
    text(388, 3, (session_.ccBank == 0 ? "16 " : "70 ") +
                     juce::String(ccFocusScreen_ ? "SCR" : "SYN") +
                     (engine_.lfoCcLock() ? " LK" : ""));
    addHit(388, 0, 88, 16, H_OPT, -1);

    // ---- Tabs (y 19..36) ----
    const char* tabs[5] = {"TRACKS", "SYNTH", "ARP", "LFO", "FX"};
    const int txs[5] = {3, 60, 106, 146, 186};
    const int tws[5] = {55, 44, 38, 38, 44};
    for (int i = 0; i < 5; ++i) {
        if (i == tab_) rect(txs[i], 19, tws[i], 17);
        else hline(txs[i], 35, tws[i]);
        text(txs[i] + 3, 24, tabs[i]);
        addHit(txs[i], 19, tws[i], 17, H_TAB, i);
    }
    text(344, 24, "PAL"); addHit(344, 19, 30, 17, H_PAL, 0);
    text(378, 24, "MAP"); addHit(378, 19, 30, 17, H_MAP, 0);
    text(412, 24, "OPT"); addHit(412, 19, 36, 17, H_OPT, -1);
    text(452, 24, "?");   addHit(452, 19, 18, 17, H_HELP, 0);
    hline(0, 37, kVW);

    const int bodyY = 40;
    auto lfoBadge = [&](int ch, int slot) -> juce::String {
        const bool dep = std::fabs(engine_.lfoDepth(ch, 0)) > 0.001f || std::fabs(engine_.lfoDepth(ch, 1)) > 0.001f || std::fabs(engine_.lfoDepth(ch, 2)) > 0.001f;
        if (!dep) return juce::String();
        const int d0 = engine_.lfoTargetDest(ch, 0);
        const int d1 = engine_.lfoTargetDest(ch, 1);
        const int d2 = engine_.lfoTargetDest(ch, 2);
        juce::String s;
        if (d0 == slot + 1 || d0 == 17 + slot) s += engine_.lfoCcLock() ? "L1*" : "L1";
        if (d1 == slot + 1 || d1 == 17 + slot) s += engine_.lfoCcLock() ? "L2*" : "L2";
        if (d2 == slot + 1 || d2 == 17 + slot) s += engine_.lfoCcLock() ? "L3*" : "L3";
        return s;
    };
    if (tab_ == 0) {
        const int cols = 4;
        const int tw = 114, th = 60, gx = 6, gy = bodyY;
        const int n = prof.activeChannels;
        for (int i = 0; i < n; ++i) {
            const int col = i % cols, row = i / cols;
            const int x = gx + col * (tw + 3);
            const int y = gy + row * (th + 3);
            chamfer(x, y, tw, th);
            if (i == tracksFocus_) rect(x + 1, y + 1, tw - 2, th - 2);
            const Module* tm = engine_.module(i);
            text(x + 3, y + 3, "CH" + juce::String(i + 1));
            text(x + 3, y + 15, tm ? tm->id() : "NONE");
            text(x + 3, y + 27, "RX:" + juce::String(i + 1));
            const uint32_t nc = engine_.channelNoteCount(i);
            if (nc != lastChNote_[i]) { lastChNote_[i] = nc; chNoteFlash_[i] = 1.0f; }
            if (chNoteFlash_[i] > 0.4f) text(x + 60, y + 3, "NOTE");
            bar(x + 3, y + 42, tw - 6, 10, engine_.trackPeak(i));
            addHit(x, y, tw, th, H_TRACKSELECT, i);
        }
    } else if (tab_ == 1) {
        const int mSlot = (mod != nullptr) ? mod->machineChoiceParamIndex() : -1;
        const int mChoice = currentMachineChoice();
        const bool strataPageA = (page_ == 0 && mod != nullptr && std::string(mod->id()) == "strata");
        if (strataPageA) {
            // Left 2x4 compact controls
            for (int i = 0; i < 8; ++i) {
                const int col = i % 2, row = i / 2;
                const int cx = 6 + col * 116;
                const int cy = bodyY + row * 66;
                const int idx = i;
                const ParamSpec* ps = (mod != nullptr && idx < mod->numParams()) ? &mod->params()[idx] : nullptr;
                float v = 0.0f;
                if (mod != nullptr) {
                    v = engine_.paramMirror(selectedChannel_, idx);
                    if (v < 0.0f) v = static_cast<float>(session_.channelParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(idx)]);
                }
                // name left + readout right
                const char* nm = ps ? ps->name : "----";
                text(cx, cy, nm);
                juce::String ro = ps ? valueReadout(*ps, v) : juce::String("--");
                text(cx + 70, cy, ro);
                // compact control
                if (i == 0) {
                    std::string bankName = "ANALOG";
                    const auto* mod = engine_.module(selectedChannel_);
                    int bankCount = mod ? mod->dynamicChoiceCount(0) : 8;
                    if (bankCount < 1) bankCount = 8;
                    float v = 0.0f;
                    if (mod != nullptr) {
                        v = engine_.paramMirror(selectedChannel_, 0);
                        if (v < 0.0f) v = static_cast<float>(session_.channelParam[static_cast<size_t>(selectedChannel_)][0]);
                    }
                    int bankIdx = std::clamp(int(std::lround(v * float(bankCount - 1))), 0, bankCount - 1);
                    if (mod) {
                        const char* lbl = mod->dynamicChoiceLabel(0, bankIdx);
                        if (lbl) bankName = lbl;
                    }
                    drawChoiceLabel(cx, cy + 10, 110, 32, bankName.c_str());
                } else {
                    rect(cx, cy + 10, 110, 32);
                    bool unipolar = (i==1||i==3||i==4||i==5);
                    if (unipolar) {
                        int fill = (int)(v * 106);
                        for (int yy = cy+12; yy < cy+40; ++yy)
                            for (int xx = cx+2; xx < cx+2+fill; ++xx)
                                if (xx>=0&&yy>=0&&xx<kVW&&yy<kVH) fb_[(size_t)yy*kVW+xx] = true;
                    } else {
                        int center = cx + 55;
                        vline(center, cy+12, 28);
                        int barW = int(std::lround((v - 0.5f) * 2.0f * float(110/2 - 3)));
                        if (barW > 0) for (int yy = cy+12; yy < cy+40; ++yy) for (int xx = center; xx < center+barW; ++xx) if (xx>=0&&yy>=0&&xx<kVW&&yy<kVH) fb_[(size_t)yy*kVW+xx]=true;
                        if (barW < 0) for (int yy = cy+12; yy < cy+40; ++yy) for (int xx = center+barW; xx < center; ++xx) if (xx>=0&&yy>=0&&xx<kVW&&yy<kVH) fb_[(size_t)yy*kVW+xx]=true;
                    }
                }
                text(cx, cy + 45, "CC" + juce::String(ccForSlot(session_.ccBank, idx)));
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(cx + 49, cy + 55, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = cy + 55; yy < cy + 59; ++yy) hline(cx + 49, yy, 12);
                    px(cx + 46, cy + 55); px(cx + 45, cy + 56); px(cx + 46, cy + 57);
                    px(cx + 63, cy + 55); px(cx + 64, cy + 56); px(cx + 63, cy + 57);
                }
                drawCcFlashStrata(ccFlashSynth_[idx], cx, cy);
                addHit(cx, cy + 10, 110, 32, H_PARAM, idx);
            }
            // [USER...] pill: open the user wavetable browser at any time.
            rect(6, 322, 84, 14);
            text(10, 325, "[USER...]");
            addHit(6, 322, 84, 14, H_STRATA_USER_OPEN, 0);
        } else if (page_ != 2) {
        for (int i = 0; i < 8; ++i) {
            const int col = i % 4, row = i / 4;
            const int x = 6 + col * 118;
            const int y = bodyY + row * 126;
            const int idx = page_ * 8 + i;
            const ParamSpec* ps = (mod != nullptr && idx < mod->numParams()) ? &mod->params()[idx] : nullptr;
            const bool md = (mSlot >= 0);
            if (md && !mod->isParamSlotActive(idx, mChoice)) {
                rect(x, y + 12, 108, 60);  // authentic empty MD box: border only
                continue;
            }
            const char* nm = md ? mod->dynamicParamName(idx, mChoice)
                                : (ps ? ps->name : "----");
            text(x, y, nm);
            float v = 0.0f;
            if (mod != nullptr) {
                v = engine_.paramMirror(selectedChannel_, idx);
                if (v < 0.0f)
                    v = static_cast<float>(session_.channelParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(idx)]);
            }
            if (ps && ps->hint == WidgetHint::PdCurve) {
                float am = engine_.paramMirror(selectedChannel_, 0);  // AMOUNT
                if (am < 0.0f) am = 0.5f;
                drawPdCurve(x, y + 12, 108, 60, choiceIndex(ps->numChoices, v), am);
            }
            else if (ps && ps->hint == WidgetHint::Choice)
                drawChoiceLabel(x, y + 12, 108, 60, choiceLabel(*ps, v));
            else
                drawWidget(ps ? ps->hint : WidgetHint::Dial, x, y + 12, 108, 60, v, idx);
            const juce::String ro = (md && idx >= 8) ? (juce::String(static_cast<int>(std::lround(v * 127.0f))))
                                                     : (ps ? valueReadout(*ps, v) : juce::String("--"));
            text(x, y + 78, ro);
            text(x + 66, y + 78, "CC" + juce::String(ccForSlot(session_.ccBank, idx)));
            const juce::String sbd = lfoBadge(selectedChannel_, idx);
            if (sbd.isNotEmpty()) text(x + 90, y + 78, sbd);
            if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
            if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
            }
            drawCcFlash(ccFlashSynth_[idx], x, y);
            addHit(x, y + 12, 108, 60, H_PARAM, idx);
        }
} else {
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                if (mod == nullptr || i >= mod->numConfigParams()) {
                    rect(x, y + 12, 108, 60);
                    continue;
                }
                const ParamSpec& ps = mod->configParams()[static_cast<size_t>(i)];
                const int idx = i;
                float v = engine_.configMirror(selectedChannel_, idx);
                if (v < 0.0f) v = static_cast<float>(session_.channelConfigParam[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(idx)]);
                if (v < 0.0f) v = 0.5f;
                text(x, y, ps.name);
                if (ps.hint == WidgetHint::Choice) drawChoiceLabel(x, y + 12, 108, 60, choiceLabel(ps, v));
                else drawWidget(ps.hint, x, y + 12, 108, 60, v, idx);
                const juce::String ro = valueReadout(ps, v);
                text(x, y + 78, ro);
                text(x + 66, y + 78, "CFG");
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                addHit(x, y + 12, 108, 60, H_CFG, idx);
            }
        }
        if (strataPageA) {
            const int vx0=242, vy0=40, vw=232, vh=256;
            rect(vx0, vy0, vw, vh);
            // read params
            float bankF = engine_.paramMirror(selectedChannel_, 0); if (bankF<0) bankF=0;
            float pos = engine_.modulatedParamMirror(selectedChannel_, 1); if (pos<0) pos = engine_.paramMirror(selectedChannel_, 1); if (pos<0) pos=0.25f;
            float warp = engine_.modulatedParamMirror(selectedChannel_, 2); if (warp<0) warp = engine_.paramMirror(selectedChannel_, 2); if (warp<0) warp=0; warp = warp*2.0f-1.0f;
            float fold = engine_.modulatedParamMirror(selectedChannel_, 3); if (fold<0) fold = engine_.paramMirror(selectedChannel_, 3); if (fold<0) fold=0;
            const auto* strataMod = dynamic_cast<const StrataModule*>(mod);
            auto lib = strataMod ? strataMod->library() : nullptr;
            int bankCount = lib ? (int)lib->banks.size() : 8;
            if (bankCount < 1) bankCount = 8;
            int bankIdx = std::clamp((int)std::lround(bankF * (float)(bankCount - 1)), 0, bankCount - 1);
            // smooth audio env from channel peak
            float peak = std::clamp(engine_.channelPeak(selectedChannel_), 0.0f, 1.0f);
            if (peak > strataAudioEnv_) strataAudioEnv_ = peak; else strataAudioEnv_ *= 0.80f;
            int activeSlice = std::clamp((int)std::lround(pos * 17.0f), 0, 17);
            int waveW = 194;
            std::array<int, 232> horizon;
            horizon.fill(vy0+vh-2);
            for (int s=0; s<18; ++s) {
                float t = (float)s / 17.0f;
                int x0 = 250 + (int)(t*24);
                int baseY = 274 - (int)(t*200);
                float amp = (11.0f + strataAudioEnv_ * 14.0f) * (1.0f - 0.2f*t);
                if (s == activeSlice) amp *= 1.15f;
                int prevY = -1;
                bool firstPt = true;
                for (int dx=0; dx<waveW; ++dx) {
                    float phase = (float)dx / (float)std::max(1, waveW-1);
                    if (warp != 0) {
                        if (warp > 0) phase = std::pow(phase, 1.0f + warp*2.0f);
                        else phase = 1.0f - std::pow(1.0f - phase, 1.0f - warp*2.0f);
                    }
                    phase = std::clamp(phase, 0.0f, 1.0f);
                    float sPos = phase * 255.0f;
                    // real wavetable lookup
                    float raw = 0.0f;
                    if (lib && bankIdx >= 0 && bankIdx < (int)lib->banks.size()) {
                        const auto& bank = lib->banks[bankIdx];
                        float fPos = t * (float)(strata::WavetableBank::kFrames - 1);
                        int f0 = (int)fPos; int f1 = std::min(strata::WavetableBank::kFrames-1, f0+1); float fFrac = fPos - (float)f0;
                        int i0 = (int)sPos; int i1 = (i0+1)&255; float frac = sPos - (float)i0;
                        float s0a = (1.0f-frac)*bank.data[f0][i0] + frac*bank.data[f0][i1];
                        float s1a = (1.0f-frac)*bank.data[f1][i0] + frac*bank.data[f1][i1];
                        raw = (1.0f-fFrac)*s0a + fFrac*s1a;
                        if (fold > 0.001f) raw = std::sin(raw * (1.0f + fold*3.5f));
                    } else {
                        raw = sinf((sPos)/255.0f * 6.2831853f * (1.0f + bankIdx*0.5f));
                        if (fold > 0.001f) raw = std::sin(raw * (1.0f + fold*3.5f));
                    }
                    int y = (int)(baseY - raw * amp);
                    y = std::clamp(y, vy0+2, vy0+vh-3);
                    int x = x0 + dx;
                    if (x < vx0+2 || x >= vx0+vw-2) { prevY = y; firstPt = false; continue; }
                    int& hz = horizon[x - (vx0+2)];
                    if (y < hz) {
                        if (!firstPt && prevY >= 0) {
                            int a=std::min(prevY,y), b=std::max(prevY,y);
                            for (int yy=a; yy<=b; ++yy) if (yy<hz && x>=0 && yy>=0 && x<kVW && yy<kVH) fb_[(size_t)yy*kVW+x]=true;
                        }
                        if (x>=0 && y>=0 && x<kVW && y<kVH) fb_[(size_t)y*kVW+x]=true;
                        hz = y;
                    }
                    prevY = y; firstPt = false;
                }
                if (s == activeSlice) {
                    int ax = x0 - 8, ay = baseY;
                    if (ax>=0 && ay>=0 && ax<kVW && ay<kVH) fb_[(size_t)ay*kVW+ax] = true;
                    if (ax+1>=0 && ay-1>=0 && ax+1<kVW && ay-1<kVH) fb_[(size_t)(ay-1)*kVW+(ax+1)] = true;
                    if (ax+1>=0 && ay+1>=0 && ax+1<kVW && ay+1<kVH) fb_[(size_t)(ay+1)*kVW+(ax+1)] = true;
                }
            }
            text(vx0+4, vy0+4, "STRATA");
            addHit(vx0, vy0, vw, vh, H_STRATA_3D, 0);
        }
const int pc = pageCount();
        for (int p = 0; p < pc; ++p) {
            const int px0 = 222 + p * 18;
            const int py0 = 322;
            const char* lbl = (p == 0) ? "A" : (p == 1) ? "B" : "C";
            if (p == page_) { rect(px0, py0, 14, 14); text(px0 + 4, py0 + 3, lbl); }
            else rect(px0 + 1, py0 + 1, 11, 11);
            addHit(px0, py0, 15, 15, H_PAGE, p);
        }
    } else if (tab_ == 2) {
        if (mod == nullptr || !mod->supportsArp()) {
            text(60, 140, "ARP N/A FOR THIS MODULE");
        } else {
            static const char* arpNames[8] = {"ARP", "MODE", "RATE", "OCT", "GATE", "SWING", "VEL", "BPM"};
            static const char* arpChoices0[3] = {"OFF", "ON", "HOLD"};
            static const char* arpChoices1[6] = {"UP", "DOWN", "UP-DN", "DN-UP", "RAND", "ORDER"};
            static const char* arpChoices2[8] = {"1/1", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
            static const char* arpChoices3[4] = {"1", "2", "3", "4"};
            static const char* arpChoices6[3] = {"KEY", "FIX", "ACC"};
            const double arpDef[8] = {0.0, 0.0, 0.25, 0.0, 0.444, 0.0, 0.0, 0.4};
            auto arpChoice = [&](int i, float v) -> juce::String {
                const int idx = std::clamp(static_cast<int>(v * (i == 1 ? 6 : i == 2 ? 8 : i == 3 ? 4 : 3)), 0, 99);
                switch (i) {
                    case 0: return arpChoices0[std::min(2, idx)];
                    case 1: return arpChoices1[std::min(5, idx)];
                    case 2: return arpChoices2[std::min(7, idx)];
                    case 3: return arpChoices3[std::min(3, idx)];
                    case 6: return arpChoices6[std::min(2, idx)];
                    default: return juce::String();
                }
            };
            const bool clkActive = g_midiClock.isActiveNow();
            const double clkBpm = g_midiClock.bpm.load(std::memory_order_relaxed);
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                float v = engine_.arpMirror(selectedChannel_, i);
                if (v < 0.0f) v = static_cast<float>(arpDef[i]);
                juce::String readout;
                WidgetHint hw = WidgetHint::Dial;
                switch (i) {
                    case 0: case 1: case 2: case 3: case 6: hw = WidgetHint::Choice; readout = arpChoice(i, v); break;
                    case 4: readout = juce::String(0.10 + v * 0.90, 2); break;
                    case 5: readout = juce::String(0.50 + v * 0.25, 2); break;
                    default: {
                        const double intBpm = 40.0 + v * 200.0;
                        readout = (clkActive && clkBpm > 1.0) ? ("CLK " + juce::String(clkBpm, 0)) : ("INT " + juce::String(intBpm, 0));
                        break;
                    }
                }
                text(x, y, arpNames[i]);
                if (hw == WidgetHint::Choice) drawChoiceLabel(x, y + 12, 108, 60, readout);
                else drawWidget(hw, x, y + 12, 108, 60, v, i);
                text(x, y + 78, readout);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashArp_[i], x, y);
                addHit(x, y + 12, 108, 60, H_PARAM, i);
            }
        }
    } else if (tab_ == 3) {
        static const char* lfoNames[8] = {"DEST", "WAVE", "SPD", "MULT", "FADE", "PHASE", "MODE", "DEPTH"};
        static const char* multCh[8] = {"FREE", "x0.25", "x0.5", "x1", "x2", "x4", "x8", "x16"};
        static const char* modeCh[4] = {"FREE", "TRIG", "HOLD", "ONE"};
        static const char* waveCh[7] = {"TRI", "SIN", "SQR", "SAW", "RMP", "EXP", "RND"};
        static const char* tnames[8] = {"GAIN", "LOW", "MID", "HIGH", "DRIVE", "DLY", "REV", "PAN"};
        const int base = lfoPage_ * 8;
        auto destName = [&](int d) -> juce::String {
            if (d <= 0) return "OFF";
            if (d <= 16) {
                const Module* m = engine_.module(selectedChannel_);
                const int s = d - 1;
                const char* nm = (m && s < m->numParams()) ? m->params()[s].name : "?";
                return juce::String("S:") + nm;
            }
            return juce::String("T:") + tnames[d - 17];
        };
        for (int i = 0; i < 8; ++i) {
            const int col = i % 4, row = i / 4;
            const int x = 6 + col * 118;
            const int y = bodyY + row * 126;
            text(x, y, lfoNames[i]);
            float v = engine_.lfoMirror(selectedChannel_, base + i);
            if (v < 0.0f) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(base + i)]);
            juce::String readout;
            if (i == 0) {
                const int di = engine_.lfoTargetDest(selectedChannel_, lfoPage_);
                const juce::String dn = destName(di);
                rect(x, y + 12, 108, 60);
                text(x + (108 - dn.length() * 6) / 2, y + 12 + 22, dn);
                hline(x + 1, y + 12 + 50, 106);
                hline(x + 1, y + 12 + 51, static_cast<int>(106.0 * (di / 24.0)));
                const int bx = x + 108 - 8, by = y + 12 + 60 - 6;
                hline(bx, by, 5); hline(bx + 1, by + 1, 3); px(bx + 2, by + 2);
                readout = dn;
            } else if (i == 1) {
                const int wi = std::min(6, static_cast<int>(v * 7.0));
                // Live PHASE preview: shift the drawn waveform horizontally.
                double phaseNorm = 0.0;
                float pv = engine_.lfoMirror(selectedChannel_, base + 5);
                if (pv < 0.0f) pv = static_cast<float>(session_.channelLfo[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(base + 5)]);
                phaseNorm = pv;
                drawLfoWave(x, y + 12, 108, 60, wi, phaseNorm);
                readout = waveCh[wi];
            } else if (i == 3) {
                rect(x, y + 12, 108, 60);
                const int mi = std::min(7, static_cast<int>(v * 8.0));
                for (int k = 0; k < 8; ++k) {
                    const int sx = x + 2 + k * 13;
                    rect(sx, y + 12 + 48, 11, 6);
                    if (k == mi) for (int yy = 1; yy < 5; ++yy) hline(sx, y + 12 + 48 + yy, 11);
                }
                const juce::String ml = multCh[mi];
                text(x + (108 - ml.length() * 6) / 2, y + 12 + 20, ml);
                readout = ml;
            } else if (i == 6) {
                drawWidget(WidgetHint::Choice, x, y + 12, 108, 60, v, i);
                readout = modeCh[std::min(3, static_cast<int>(v * 4.0))];
            } else {
                const WidgetHint hw = (i == 4 || i == 7) ? WidgetHint::Bipolar : WidgetHint::Dial;
                drawWidget(hw, x, y + 12, 108, 60, v, i);
                if (i == 2) readout = juce::String(v, 2);
                else if (i == 4) readout = juce::String((v - 0.5) * 2.0, 2);
                else if (i == 5) readout = juce::String(v * 360.0, 0);
                else { const int pct = static_cast<int>(std::lround((v - 0.5) * 200.0)); readout = (pct > 0 ? "+" + juce::String(pct) : juce::String(pct)) + "%"; }
            }
            text(x, y + 78, readout);
            if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
            if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
            }
            drawCcFlash(ccFlashLfo_[base + i], x, y);
            addHit(x, y + 12, 108, 60, H_LFO, base + i);
        }
        for (int p = 0; p < 3; ++p) {
            const int pipx = 222 + p * 18;
            const int py0 = 322;
            if (p == lfoPage_) { rect(pipx, py0, 14, 14); text(pipx + 4, py0 + 3, juce::String(p + 1)); }
            else rect(pipx + 1, py0 + 1, 11, 11);
            addHit(pipx, py0, 15, 15, H_PAGE, p);
        }
    } else if (tab_ == 4) {
        // ---- FX tab: 4 sub-pages (STRIP, INSERT, SEND, COMP) ----
        const char* subNames[4] = {"1:STRIP", "2:INSERT", "3:SEND", "4:COMP"};
        const int subX[4] = {6, 126, 246, 366};
        const int subW = 108;
        for (int p = 0; p < 4; ++p) {
            if (p == fxPage_) {
                for (int yy = 303; yy < 317; ++yy) hline(subX[p], yy, subW);
                textInv(subX[p] + 4, 306, subNames[p]);
            } else {
                rect(subX[p], 303, subW, 14);
                text(subX[p] + 4, 306, subNames[p]);
            }
            addHit(subX[p], 303, subW, 14, H_FX_PAGE, p);
        }

        // Solid-fill helper (paint() has no R; rect() is outline-only).
        auto fillBox = [&](int x, int y, int w, int h) {
            for (int yy = y; yy < y + h; ++yy)
                for (int xx = x; xx < x + w; ++xx)
                    if (xx >= 0 && xx < kVW && yy >= 0 && yy < kVH)
                        fb_[static_cast<size_t>(yy) * kVW + static_cast<size_t>(xx)] = true;
        };

        static const char* insSlotLabels[7] = {"SAT", "CRSH", "FOLD", "CHORUS", "PHASER", "FLANGE", "FILTER"};

        if (fxPage_ == 0) {
            // ---- STRIP: LVL, LOW, MID, HI, INS, DLY, REV, PAN ----
            const int insT = std::clamp(engine_.trackInsertType(selectedTrack_), 0, 6);
            const char* names[8] = {"LVL", "LOW", "MID", "HI", insSlotLabels[insT], "DLY", "REV", "PAN"};
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                text(x, y, names[i]);
                float v = 0.0f;
                const float mir = engine_.fxMirror(i);
                if (mir >= 0.0f) v = mir;
                else {
                    switch (i) {
                        case 0: v = session_.trackGain[static_cast<size_t>(selectedTrack_)] / 2.0f; break;
                        case 1: v = (session_.trackLow[static_cast<size_t>(selectedTrack_)] + 24.0) / 48.0; break;
                        case 2: v = (session_.trackMid[static_cast<size_t>(selectedTrack_)] + 24.0) / 48.0; break;
                        case 3: v = (session_.trackHigh[static_cast<size_t>(selectedTrack_)] + 24.0) / 48.0; break;
                        case 4: v = engine_.insertMirror(selectedTrack_, i); if (v < 0.0f) v = session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(i)]; break;
                        case 5: v = session_.trackSendDelay[static_cast<size_t>(selectedTrack_)]; break;
                        case 6: v = session_.trackSendReverb[static_cast<size_t>(selectedTrack_)]; break;
                        case 7: v = (session_.trackPan[static_cast<size_t>(selectedTrack_)] + 1.0) / 2.0; break;
                    }
                }
                drawWidget(i == 7 ? WidgetHint::Bipolar : WidgetHint::Level, x, y + 12, 108, 60, v, i);
                const double disp = (i == 7) ? session_.trackPan[static_cast<size_t>(selectedTrack_)] : v * (i == 0 ? 2.0 : 1.0);
                text(x, y + 78, juce::String(disp, 2));
                const juce::String bd = lfoBadge(selectedChannel_, i);
                if (bd.isNotEmpty()) text(x + 70, y + 78, bd);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashTrk_[i], x, y);
                addHit(x, y + 12, 108, 60, H_FX, i);
            }
            // Bottom pills at y=322
            rect(6, 322, 100, 14);
            text(10, 325, juce::String("[INS:") + insSlotLabels[insT] + "]");
            addHit(6, 322, 100, 14, H_FX_INS_TYPE, 0);
            const int nTrk = std::max(1, session_.profile.activeChannels);
            rect(110, 322, 72, 14);
            text(114, 325, "[TRK:T" + juce::String(selectedTrack_ + 1) + "]");
            addHit(110, 322, 72, 14, H_FX_TRACK, (selectedTrack_ + 1) % nTrk);
            rect(186, 322, 84, 14);
            text(190, 325, "[EDIT INS ->]");
            addHit(186, 322, 84, 14, H_FX_PAGE, 1);
            const bool bypass = engine_.trackInsertBypass(selectedTrack_);
            if (bypass) { fillBox(274, 322, 56, 14); textInv(278, 325, "BYPASSED"); }
            else { rect(274, 322, 56, 14); text(278, 325, "[ACTIVE]"); }
            addHit(274, 322, 56, 14, H_FX_BYPASS, 0);
        } else if (fxPage_ == 1) {
            // ---- INSERT: 8 params from TrackInsert::paramSpecs ----
            const int insT = std::clamp(engine_.trackInsertType(selectedTrack_), 0, 6);
            auto specs = TrackInsert::paramSpecs(insT);
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                text(x, y, specs[static_cast<size_t>(i)].name);
                float v = engine_.insertMirror(selectedTrack_, i);
                if (v < 0.0f) v = static_cast<float>(session_.trackInsertParam[static_cast<size_t>(selectedTrack_)][static_cast<size_t>(i)]);
                if (v < 0.0f) v = 0.5f;
                WidgetHint hw = specs[static_cast<size_t>(i)].hint;
                juce::String readout;
                if (hw == WidgetHint::Choice) {
                    readout = choiceLabel(specs[static_cast<size_t>(i)], v);
                    drawChoiceLabel(x, y + 12, 108, 60, readout);
                } else {
                    drawWidget(hw, x, y + 12, 108, 60, v, i);
                    readout = valueReadout(specs[static_cast<size_t>(i)], v);
                }
                text(x, y + 78, readout);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashTrk_[i], x, y);
                addHit(x, y + 12, 108, 60, H_FX, i);
            }
            // Bottom pills at y=322
            rect(6, 322, 100, 14);
            text(10, 325, juce::String("[INS:") + insSlotLabels[insT] + "]");
            addHit(6, 322, 100, 14, H_FX_INS_TYPE, 0);
            const int nTrk = std::max(1, session_.profile.activeChannels);
            rect(110, 322, 72, 14);
            text(114, 325, "[TRK:T" + juce::String(selectedTrack_ + 1) + "]");
            addHit(110, 322, 72, 14, H_FX_TRACK, (selectedTrack_ + 1) % nTrk);
            const bool bypass = engine_.trackInsertBypass(selectedTrack_);
            if (bypass) { fillBox(186, 322, 56, 14); textInv(190, 325, "BYPASSED"); }
            else { rect(186, 322, 56, 14); text(190, 325, "[ACTIVE]"); }
            addHit(186, 322, 56, 14, H_FX_BYPASS, 0);
            rect(246, 322, 56, 14);
            text(250, 325, "[RST]");
            addHit(246, 322, 56, 14, H_FX_RESET, 0);
        } else if (fxPage_ == 2) {
            // ---- SEND: DLYTIME, DLYFB, DLYMIX, REVSIZE, REVMIX, DLYDAMP, REVDEC, REVDAMP ----
            const char* names[8] = {"DLYTIME", "DLYFB", "DLYMIX", "REVSIZE", "REVMIX", "DLYDAMP", "REVDEC", "REVDAMP"};
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                text(x, y, names[i]);
                float v = 0.0f;
                const float mir = engine_.masterMirror(i);
                if (mir >= 0.0f) v = mir;
                else {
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
                }
                WidgetHint hw = WidgetHint::Level;
                juce::String readout = juce::String(v, 2);
                if (i == 0) {
                    hw = WidgetHint::Choice;
                    double dd = session_.delayDivision;
                    int di = 0; double best = 1e9;
                    for (int k = 0; k < 12; ++k) { double d = std::fabs(kDelayDivisions[k].beats - dd); if (d < best) { best = d; di = k; } }
                    readout = kDelayDivisions[di].label;
                }
                if (hw == WidgetHint::Choice) drawChoiceLabel(x, y + 12, 108, 60, readout);
                else drawWidget(hw, x, y + 12, 108, 60, v, i);
                text(x, y + 78, readout);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashMaster_[i], x, y);
                addHit(x, y + 12, 108, 60, H_MASTER, i);
            }
            // Bottom pills at y=322
            static const char* dlyLabels[3] = {"CLN", "TAPE", "BBD"};
            static const char* revLabels[3] = {"HALL", "SPRG", "PLAT"};
            const int dt = std::clamp(engine_.delayType(), 0, 2);
            const int rt = std::clamp(engine_.reverbType(), 0, 2);
            rect(6, 322, 92, 14);
            text(10, 325, juce::String("[DLY:") + dlyLabels[dt] + "]");
            addHit(6, 322, 92, 14, H_DLYTYPE, 0);
            rect(102, 322, 92, 14);
            text(106, 325, juce::String("[REV:") + revLabels[rt] + "]");
            addHit(102, 322, 92, 14, H_REVTYPE, 0);
            rect(198, 322, 64, 14);
            text(202, 325, session_.delayPingPong ? "DLY:PP" : "DLY:ST");
            addHit(198, 322, 64, 14, H_PP, 0);
            const int ch = selectedChannel_;
            const float dly = engine_.trackSendDelay(ch);
            const float rev = engine_.trackSendReverb(ch);
            if (dly <= 0.0f && rev <= 0.0f) {
                rect(266, 322, 144, 14);
                text(270, 325, "CH" + juce::String(ch + 1) + " [NO SND -> +35%]");
                addHit(266, 322, 144, 14, H_MASTERSND, 0);
            } else {
                juce::String label = "CH" + juce::String(ch + 1) + " [D" +
                                     juce::String((int)(dly * 100 + 0.5f)) + "% R" +
                                     juce::String((int)(rev * 100 + 0.5f)) + "%]";
                rect(266, 322, 144, 14);
                text(270, 325, label);
                addHit(266, 322, 144, 14, H_MASTERSND, 0);
            }
        } else {
            // ---- COMP: SCS, C.ATK, C.REL, SC.HPF, C.MIX, THR, RATIO, GAIN ----
            const char* names[8] = {"SCS", "C.ATK", "C.REL", "SC.HPF", "C.MIX", "THR", "RATIO", "GAIN"};
            const int maxSide = session_.profile.activeChannels;
            auto scsName = [&]() -> juce::String {
                int src = engine_.masterScSource();
                if (src <= 0) return "MAIN";
                if (src <= 16) { if (src > maxSide) src = maxSide; return "TRK" + juce::String(src); }
                int ch = src - 16; if (ch > maxSide) ch = maxSide; return "CH" + juce::String(ch);
            };
            for (int i = 0; i < 8; ++i) {
                const int col = i % 4, row = i / 4;
                const int x = 6 + col * 118;
                const int y = bodyY + row * 126;
                text(x, y, names[i]);
                float v = 0.0f;
                const float mir = engine_.masterMirror(8 + i);
                if (mir >= 0.0f) v = mir;
                else {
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
                WidgetHint hw = WidgetHint::Level;
                juce::String readout = juce::String(v, 2);
                switch (i) {
                    case 0: hw = WidgetHint::Choice; readout = scsName(); break;
                    case 1: hw = WidgetHint::Envelope; readout = juce::String(0.5 * std::pow(200.0, v), 1) + "ms"; break;
                    case 2: hw = WidgetHint::Envelope; readout = juce::String(15.0 * std::pow(80.0, v), 0) + "ms"; break;
                    case 3: hw = WidgetHint::Filter; readout = juce::String(v * 2000.0, 0); break;
                    case 4: hw = WidgetHint::Level; break;
                    case 5: case 6: hw = WidgetHint::Comp; break;
                    default: hw = WidgetHint::Level; break;
                }
                if (hw == WidgetHint::Choice) drawChoiceLabel(x, y + 12, 108, 60, readout);
                else drawWidget(hw, x, y + 12, 108, 60, v, 8 + i);
                text(x, y + 78, readout);
                if (focusLevel_ == 1 && gridRow_ == row && gridCol_ == col) rect(x + 48, y + 90, 12, 4);
                if (focusLevel_ == 2 && gridRow_ == row && gridCol_ == col) {
                    for (int yy = y + 90; yy < y + 94; ++yy) hline(x + 48, yy, 12);
                    px(x + 45, y + 90); px(x + 44, y + 91); px(x + 45, y + 92);
                    px(x + 62, y + 90); px(x + 63, y + 91); px(x + 62, y + 92);
                }
                drawCcFlash(ccFlashMaster_[8 + i], x, y);
                addHit(x, y + 12, 108, 60, H_MASTER, 8 + i);
            }
            // Bottom pill: GR readout
            rect(6, 322, 100, 14);
            text(10, 325, juce::String("[GR ") + juce::String(engine_.compGainReduction(), 0) + "%]");
            addHit(6, 322, 100, 14, H_NONE, 0);
        }
    }

    // ---- Bottom telemetry bar (y 340..359) ----
    const int ty = kMainH - 20;
    hline(0, ty - 2, kVW);
    text(3, ty, "TRK" + juce::String(selectedTrack_ + 1));
    bar(33, ty, 60, 10, engine_.trackPeak(selectedTrack_));
    text(99, ty, "MST");
    bar(129, ty, 60, 10, engine_.masterPeak());
    text(195, ty, "GR");
    bar(219, ty, 45, 10, engine_.compGainReduction() / 100.0f);
    text(270, ty, noteFlash_ > 0.4f ? "NOTE" : "---");
    text(309, ty, "NT" + juce::String(nn));
    text(357, ty, "CC" + juce::String(cc));
    text(405, ty, prof.stereoTracks ? "ST" : "MO");
    text(435, ty, "<" + juce::String(selectedTrack_ + 1) + ">");
    addHit(432, ty - 1, 18, 13, H_TRACK, (selectedTrack_ + 15) % 16);
    addHit(459, ty - 1, 18, 13, H_TRACK, (selectedTrack_ + 1) % 16);

    // ---- Utility strip (y 360..375): visualizer pills + [REC] ----
    hline(0, kMainH - 2, kVW);  // divider at y=358
    {
        const int pillY = kMainH, pillH = 13;
        auto button = [&](int x, int w, const juce::String& label, bool active, int action, int arg) {
            chamfer(x, pillY, w, pillH);
            if (active) {
                for (int yy = pillY + 1; yy < pillY + pillH - 1; ++yy) hline(x + 1, yy, w - 2);
                textInv(x + 4, pillY + 3, label);
            } else {
                text(x + 4, pillY + 3, label);
            }
            addHit(x, pillY, w, pillH, action, arg);
        };
        button(4, 94, "[VIZ:" + juce::String(viz_.activeName()) + "]", vizModal_, H_VIZ_BROWSE, 0);
        button(101, 14, "<", false, H_VIZ_PREV, 0);
        button(118, 14, ">", false, H_VIZ_NEXT, 0);
        button(136, 70,
               viz_.autoCycle() ? ("Q:" + juce::String(viz_.cycleIntervalSec()) + "s") : "Q:OFF",
               viz_.autoCycle(), H_VIZ_Q, 0);

        // Right: recorder button (x=340..475); status text at x=214.
        const bool rec = recorder_.isRecording();
        const double elapsed = recorder_.elapsedSeconds();
        const uint64_t drop = recorder_.droppedFrames();
        if (rec) text(214, kMainH + 3, drop > 0 ? "DROP!" : "REC");
        else if (recFeedback_ > 0) text(214, kMainH + 3, "SAVED WAV");
        else if (lfoLockToast_ > 0) text(214, kMainH + 3, "LFO LOCK");
        else if (pkpWait_ > 0 && engine_.ccPickup()) text(214, kMainH + 3, "PKP WAIT");
        const int bx = 340, by = kMainH + 1, bw = 136, bh = 15;
        chamfer(bx, by, bw, bh);
        if (rec) {
            // Steady solid inverted button (no strobe): filled bright + dark cutout.
            for (int yy = by + 1; yy < by + bh - 1; ++yy) hline(bx + 1, yy, bw - 2);
            textInv(bx + 4, by + 4, "REC " + mmss(elapsed));
        } else {
            text(bx + 4, by + 4, "[REC]");
        }
        addHit(bx, by, bw, bh, H_REC, 0);
    }

    // ---- Visualizer stage (y 376..455) ----
    chamfer(2, 376, 476, 78);
    viz_.render(fb_, kVW, kVH, VizStageRect{4, 378, 472, 74});
    addHit(4, 378, 472, 74, H_VIZ_STAGE, 0);

    if (help_) {
        shadow(30, 40, 420, 280);
        chamfer(30, 40, 420, 280);
        clearBox(31, 41, 418, 278);
        text(42, 50, "KEYS");
        auto badge = [&](int x, int y, const juce::String& s) {
            const int bw = s.length() * 6 + 8;
            chamfer(x, y, bw, 12);
            text(x + 4, y + 2, s);
        };
        struct HRow { const char* key; const char* desc; };
        static const HRow rows[] = {
            {"[ F1-F6 ]", "SWITCH TABS (TRACKS..MASTER)"},
            {"[ 1 - 8 ]", "SELECT TRACK (2x = 9-16)"},
            {"[ ARROWS ]", "NAVIGATE GRID / TABS"},
            {"[ TAB ]", "CYCLE TABS (Q / E)"},
            {"[ ENTER ]", "OPEN / ACTIVATE / CONFIRM"},
            {"[ ESC ]", "CLOSE MODAL / BACK"},
            {"[ P ]", "PRESET BROWSER"},
            {"[ I ]", "AUDIO & MIDI I/O"},
            {"[ G ]", "OPTIONS (LFO LOCK/PKP)"},
            {"[ O ]", "OLED PALETTE"},
            {"[ M ]", "CHANGE MODULE"},
            {"[ F/C ]", "AUTO-FOLLOW / CC FOCUS"},
            {"[ L ]", "CC MAP / MIDI LEARN"},
            {"[ R/V/K ]", "REC / VIZ / PKP"},
        };
        int ry = 66;
        for (const auto& r : rows) {
            badge(42, ry, r.key);
            text(180, ry + 2, r.desc);
            ry += 16;
        }
    }

    if (presetBrowser_) drawPresetBrowser();
    if (ioModal_) drawIoModal();
    if (mapModal_) drawMapModal();
    if (vizModal_) drawVizModal();
    if (optModal_) drawOptModal();
    if (palModal_) drawPalModal();
    if (strataUserModal_) drawStrataUserModal();
    if (choicePopup_.open) drawChoicePopup();

    present(g);
}

void ExpanderEditor::visibilityChanged() {
    if (isShowing()) grabKeyboardFocus();
}

void ExpanderEditor::resized() {
    repaint();
}

void ExpanderEditor::writeDragToSession(int kind, int slot, float v) {
    if (kind == 4) return;  // LFO handled separately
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
            // Insert params (kind 6 logical, but uses H_FX action with slot 0..7)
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
        // Insert params (explicit kind)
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
            // MIX (slot 7) is shared with STRIP INS (trackDrive / trackMirror_[t][4]); keep them in lockstep.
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
    if (tab_ == 5) { outKind = 3; outAbsSlot = masterPage_ * 8 + gridRow_ * 4 + gridCol_; return; }
    outKind = 0; outAbsSlot = 0;
}

void ExpanderEditor::focusedRect(int& ax, int& ay, int& aw, int& ah) const {
    if (tab_ == 0) {
        const int tw = 114, th = 60, gx = 6, gy = 40;
        int col = gridCol_, row = gridRow_;
        // tracksFocus_ is absolute index; convert?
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
    const bool modalOpen = palModal_ || optModal_ || vizModal_ || mapModal_ || ioModal_ || presetBrowser_ || help_ || choicePopup_.open || strataUserModal_;
    if (modalOpen) {
        dragParam_ = -1;
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
            const Hit& h = *it;
            if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
                if (h.action == H_MODAL_BG) {
                    if (palModal_ && editingHexTarget_ != 0) { editingHexTarget_ = 0; repaint(); return; }
                    if (strataUserModal_) { strataUserModal_ = false; repaint(); return; }
                    const int bx=20,by=42,bw=440,bh=276;
                    if (x < bx || x >= bx+bw || y < by || y >= by+bh) { if (palModal_) palModal_=false; if (optModal_) optModal_=false; repaint(); }
                    return;
                }
                if (h.action == H_POPUP) { choicePopup_.open = false; repaint(); return; }
                fprintf(stderr, "hit action=%d arg=%d rect=%d,%d,%d,%d\n", h.action, h.arg, h.x,h.y,h.w,h.h);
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
    // Reverse order: later-drawn hits (e.g. modal overlay) sit on top.
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        const Hit& h = *it;
        if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
            if (h.action == H_POPUP) { choicePopup_.open = false; repaint(); return; }
            if (h.action == H_POPUPITEM) { applyChoicePopup(h.arg); return; }
            if (h.action == H_PAL && h.arg >= 0 && h.arg <= 5) {
                const int sx = 20 + 60, sw = 160;
                float t = std::clamp(float(h.x - sx) / float(std::max(1, sw - 1)), 0.0f, 1.0f);
                int v = int(std::lround(t * 255.0f));
                if (h.arg < 3) {
                    // BG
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
            if (h.action == H_MODULE) {
                if (tryOpenModulePopup(h.x, h.y, h.w, h.h)) return;
                handleHit(h.action, h.arg); return;
            }
            if (h.action == H_STRATA_3D) {
                draggingStrata3D_ = true;
                const int vx0=242, vy0=40, vw=232, vh=256;
                float t = std::clamp(float(x - vx0) / float(vw-1), 0.0f, 1.0f);
                float u = std::clamp(float(vy0 + vh - y) / float(vh-1), 0.0f, 1.0f);
                engine_.setChannelParam(selectedChannel_, 2, t); // WARP slot2
                engine_.setChannelParam(selectedChannel_, 1, u); // POS slot1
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
                    const int pslot = h.arg;  // absolute slot
                    if (tryOpenChoicePopup(ptab, pslot, h.x, h.y, h.w, h.h)) return;  // opened, don't scrub
                }
                if (h.action == H_PARAM && tab_ == 1) {
                    const Module* m = engine_.module(selectedChannel_);
                    if (m != nullptr && m->machineChoiceParamIndex() >= 0 &&
                        !m->isParamSlotActive(h.arg, currentMachineChoice()))
                        return;  // inactive MD slot: ignore clicks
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
    const bool modalOpen = palModal_ || optModal_ || vizModal_ || mapModal_ || ioModal_ || presetBrowser_ || help_ || choicePopup_.open || strataUserModal_;
    if (modalOpen) return;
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
    if (!dragMoved_ && dragParam_ >= 0) {
        const int N = discreteChoiceCount(dragKind_, dragParam_);
        if (N > 0 && N <= 4) {
            float cur = getParamNorm(dragKind_, dragParam_);
            int ci = (N <= 1) ? 0 : std::clamp(static_cast<int>(std::floor(std::clamp(cur,0.0f,0.999999f) * N)), 0, N-1);
            ci = (ci + 1) % N;
            float nv = (N <= 1) ? 0.0f : (ci + 0.5f) / N;
            // But for discrete params with specific mapping (ARP etc) value mapping same bins.
            applyParamNorm(dragKind_, dragParam_, nv);
        }
    }
    dragParam_ = -1; dragKind_ = 0; draggingPalSlider_ = -1; draggingStrata3D_ = false;
    dragMoved_ = false;
}

void ExpanderEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    const int x = vx(e.x), y = vy(e.y);
    const bool modalOpen = palModal_ || optModal_ || vizModal_ || mapModal_ || ioModal_ || presetBrowser_ || help_ || choicePopup_.open || strataUserModal_;
    if (modalOpen) return;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        const Hit& h = *it;
        if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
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
                if (discreteChoiceCount(kind, slot) > 4) return;  // >4 popup: don't reset
                resetParamDefault(kind, slot);
                repaint();
            }
            return;
        }
    }
}

void ExpanderEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    const int x = vx(e.x), y = vy(e.y);
    const bool modalOpen = palModal_ || optModal_ || vizModal_ || mapModal_ || ioModal_ || presetBrowser_ || help_ || choicePopup_.open || strataUserModal_;
    if (modalOpen) return;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        const Hit& h = *it;
        if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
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