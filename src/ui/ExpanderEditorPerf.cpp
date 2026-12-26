#include "ExpanderEditor.h"
#include "ExpanderEditorInternal.h"

#include "ProjectStore.h"
#include "PerformanceSet.h"
#include "SessionSync.h"
#include "MidiClock.h"
#include "ModuleRegistry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace expander {

namespace {
std::string twoDigit(int v) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02d", v);
    return std::string(buf);
}
}  // namespace

void ExpanderEditor::refreshProjectList() {
    projectList_ = ProjectStore::list();
    const int n = static_cast<int>(projectList_.size());
    if (n == 0) projectIndex_ = 0;
    else projectIndex_ = std::clamp(projectIndex_, 0, n - 1);
}

void ExpanderEditor::openProjectBrowser(int assignPerfSlot) {
    projectAssignPerfSlot_ = assignPerfSlot;
    projectBrowser_ = true;
    projectMode_ = 0;
    projectIndex_ = 0;
    refreshProjectList();
    repaint();
}

void ExpanderEditor::closeProjectBrowser() {
    projectBrowser_ = false;
    projectMode_ = 0;
    projectAssignPerfSlot_ = -1;
    repaint();
}

void ExpanderEditor::loadProjectAt(int index) {
    if (index < 0 || index >= static_cast<int>(projectList_.size())) return;
    if (projectAssignPerfSlot_ >= 0) {
        perfSet_.slots[static_cast<size_t>(projectAssignPerfSlot_)].projectName = projectList_[static_cast<size_t>(index)];
        preloadPerformanceSet();
        savePerfSet();
        closeProjectBrowser();
        return;
    }
    ProjectStore::loadIntoSession(projectList_[static_cast<size_t>(index)], session_);
    applySessionToEngine(engine_, session_);
    lastFlwChannel_ = -1;
    page_ = std::min(page_, pageCount() - 1);
    closeProjectBrowser();
}

void ExpanderEditor::saveProjectCurrent() {
    engine_.syncToSession(session_);
    if (session_.currentProjectName.empty()) {
        projectMode_ = 1;
        projectName_ = "PROJ-01";
        repaint();
        return;
    }
    ProjectStore::saveFromSession(session_.currentProjectName, session_);
    refreshProjectList();
    repaint();
}

void ExpanderEditor::saveProjectNamed() {
    engine_.syncToSession(session_);
    const std::string name = projectName_.isEmpty() ? std::string("PROJ-01") : projectName_.toStdString();
    ProjectStore::saveFromSession(name, session_);
    session_.currentProjectName = name;
    projectMode_ = 0;
    refreshProjectList();
    if (projectAssignPerfSlot_ >= 0) {
        perfSet_.slots[static_cast<size_t>(projectAssignPerfSlot_)].projectName = name;
        preloadPerformanceSet();
        savePerfSet();
        projectAssignPerfSlot_ = -1;
    }
    repaint();
}

void ExpanderEditor::deleteProjectAt(int index) {
    if (index < 0 || index >= static_cast<int>(projectList_.size())) return;
    ProjectStore::remove(projectList_[static_cast<size_t>(index)]);
    refreshProjectList();
    repaint();
}

void ExpanderEditor::newProjectInit() {
    ProjectStore::resetProjectInSession(session_);
    applySessionToEngine(engine_, session_);
    lastFlwChannel_ = -1;
    page_ = std::min(page_, pageCount() - 1);
    closeProjectBrowser();
}

void ExpanderEditor::drawProjectBrowser() {
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
    const int bx = 40, by = 42, bw = 400, bh = 280;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    clearBox(bx + 1, by + 1, bw - 2, bh - 2);
    juce::String header = (projectAssignPerfSlot_ >= 0)
                              ? ("ASSIGN PAD " + juce::String(projectAssignPerfSlot_ + 1))
                              : juce::String("PROJECTS");
    if (!session_.currentProjectName.empty()) header += "  [" + juce::String(session_.currentProjectName) + "]";
    if (header.length() > 34) header = header.substring(0, 34);
    text(bx + 6, by + 6, header);
    // action pills
    int px = bx + bw - 196;
    const int py = by + 4, ph = 11;
    auto pill = [&](const char* label, int action) {
        const int w = static_cast<int>(std::strlen(label)) * 6 + 8;
        chamfer(px, py, w, ph);
        text(px + 4, py + 2, label);
        addHit(px, py, w, ph, action, 0);
        px += w + 4;
    };
    pill("[NEW]", H_PRJ_NEW);
    pill("[SAVE]", H_PRJ_SAVE);
    pill("[SAVE AS]", H_PRJ_SAVEAS);
    pill("[DEL]", H_PRJ_DEL);
    if (projectMode_ == 1) {
        text(bx + 6, by + 22, "NAME:");
        text(bx + 40, by + 22, projectName_.isEmpty() ? "_" : projectName_);
        text(bx + 6, by + 40, "ENTER=SAVE  ESC=CANCEL");
    } else {
        const int n = static_cast<int>(projectList_.size());
        if (n == 0) {
            text(bx + 6, by + 22, "(no projects)");
        } else {
            const int maxShow = 14;
            const int start = std::clamp(projectIndex_ - maxShow / 2, 0, std::max(0, n - maxShow));
            for (int r = 0; r < maxShow && start + r < n; ++r) {
                const int idx = start + r;
                const int ly = by + 20 + r * 12;
                if (idx == projectIndex_) {
                    for (int yy = ly - 1; yy < ly + 10; ++yy) hline(bx + 4, yy, bw - 8);
                    textInv(bx + 8, ly, projectList_[static_cast<size_t>(idx)]);
                } else {
                    text(bx + 8, ly, projectList_[static_cast<size_t>(idx)]);
                }
                addHit(bx + 4, ly - 1, bw - 8, 11, H_PRJ_LOAD, idx);
            }
        }
    }
    text(bx + 6, by + bh - 12, "UP/DN ENTER=LOAD S=SAVE N=NEW DEL=DEL ESC");
}

void ExpanderEditor::loadPerfSet(const std::string& name) {
    PerformanceSet loaded;
    if (PerformanceSetStore::load(name, loaded)) perfSet_ = loaded;
    else {
        perfSet_ = PerformanceSet{};
        perfSet_.name = name.empty() ? std::string("DEFAULT") : name;
    }
    session_.activePerfSetName = perfSet_.name;
    preloadPerformanceSet();
    perfActiveSlot_ = -1;
    perfQueue_.clear();
    repaint();
}

void ExpanderEditor::savePerfSet() {
    PerformanceSetStore::save(perfSet_);
}

void ExpanderEditor::preloadPerformanceSet() {
    for (int i = 0; i < 16; ++i) {
        const std::string& pn = perfSet_.slots[static_cast<size_t>(i)].projectName;
        if (pn.empty()) {
            perfHasPreload_[static_cast<size_t>(i)] = false;
            continue;
        }
        Session out;
        if (ProjectStore::loadProjectSession(pn, session_, out)) {
            perfPreloaded_[static_cast<size_t>(i)] = out;
            perfHasPreload_[static_cast<size_t>(i)] = true;
        } else {
            perfHasPreload_[static_cast<size_t>(i)] = false;
        }
    }
}

void ExpanderEditor::queuePerfSlot(int slot) {
    if (slot < 0 || slot >= 16) return;
    if (perfSet_.slots[static_cast<size_t>(slot)].projectName.empty()) return;
    auto it = std::find(perfQueue_.begin(), perfQueue_.end(), slot);
    if (it != perfQueue_.end()) {
        perfQueue_.erase(it);
        return;
    }
    double qBeats = 0.0;
    switch (perfSet_.quantize) {
        case PerfQuantize::Instant: qBeats = 0.0; break;
        case PerfQuantize::Beat1: qBeats = 1.0; break;
        case PerfQuantize::Bar1: qBeats = 4.0; break;
        case PerfQuantize::Bar2: qBeats = 8.0; break;
        case PerfQuantize::Bar4: qBeats = 16.0; break;
    }
    if (perfQueue_.empty() && (qBeats <= 0.0 || (!perfRunning_ && !g_midiClock.isActiveNow()))) {
        launchPerfSlot(slot);
        return;
    }
    perfQueue_.push_back(slot);
    if (perfQueue_.size() == 1) {
        if (qBeats > 0.0) perfTargetLaunchBeat_ = (std::floor(perfTotalBeats_ / qBeats + 1e-6) + 1.0) * qBeats;
        else perfTargetLaunchBeat_ = perfTotalBeats_;
    }
}

void ExpanderEditor::launchPerfSlot(int slot) {
    if (slot < 0 || slot >= 16) return;
    if (!perfHasPreload_[static_cast<size_t>(slot)]) {
        preloadPerformanceSet();
        if (!perfHasPreload_[static_cast<size_t>(slot)]) return;
    }
    // preserve globals
    DeviceProfile prof = session_.profile;
    std::string audioDevice = session_.audioDevice;
    std::string midiDevice = session_.midiDevice;
    int palette = session_.palette;
    std::string customBg = session_.customBg;
    std::string customFg = session_.customFg;
    std::string recordingsDir = session_.recordingsDir;
    std::string wavetablesDir = session_.wavetablesDir;
    std::string vizId = session_.vizId;
    bool vizAutoQueue = session_.vizAutoQueue;
    int vizIntervalSec = session_.vizIntervalSec;
    std::vector<std::string> vizQueue = session_.vizQueue;
    int ccBank = session_.ccBank;
    bool ccFocus = session_.ccFocus;
    bool ccPickup = session_.ccPickup;
    bool lfoCcLock = session_.lfoCcLock;
    bool usbSend = session_.usbSend;
    int activeTab = session_.activeTab;
    int selectedChannel = session_.selectedChannel;
    int selectedTrack = session_.selectedTrack;
    std::string activePerfSetName = session_.activePerfSetName;

    session_ = perfPreloaded_[static_cast<size_t>(slot)];

    session_.profile = prof;
    session_.audioDevice = audioDevice;
    session_.midiDevice = midiDevice;
    session_.palette = palette;
    session_.customBg = customBg;
    session_.customFg = customFg;
    session_.recordingsDir = recordingsDir;
    session_.wavetablesDir = wavetablesDir;
    session_.vizId = vizId;
    session_.vizAutoQueue = vizAutoQueue;
    session_.vizIntervalSec = vizIntervalSec;
    session_.vizQueue = vizQueue;
    session_.ccBank = ccBank;
    session_.ccFocus = ccFocus;
    session_.ccPickup = ccPickup;
    session_.lfoCcLock = lfoCcLock;
    session_.usbSend = usbSend;
    session_.activeTab = activeTab;
    session_.selectedChannel = selectedChannel;
    session_.selectedTrack = selectedTrack;
    session_.activePerfSetName = activePerfSetName;

    auto qit = std::find(perfQueue_.begin(), perfQueue_.end(), slot);
    if (!perfQueue_.empty() && perfQueue_.front() == slot) perfQueue_.erase(perfQueue_.begin());
    else if (qit != perfQueue_.end()) perfQueue_.erase(qit);

    applySessionToEngine(engine_, session_);
    perfActiveSlot_ = slot;
    perfSlotStartBeat_ = perfTotalBeats_;

    if (!perfQueue_.empty()) {
        double qBeats = 0.0;
        switch (perfSet_.quantize) {
            case PerfQuantize::Instant: qBeats = 0.0; break;
            case PerfQuantize::Beat1: qBeats = 1.0; break;
            case PerfQuantize::Bar1: qBeats = 4.0; break;
            case PerfQuantize::Bar2: qBeats = 8.0; break;
            case PerfQuantize::Bar4: qBeats = 16.0; break;
        }
        double curBarsBeats = static_cast<double>(std::clamp(perfSet_.slots[static_cast<size_t>(slot)].lengthBars, 1, 32)) * 4.0;
        perfTargetLaunchBeat_ = perfTotalBeats_ + ((qBeats > 0.0) ? std::min(qBeats, curBarsBeats) : curBarsBeats);
    }
    lastFlwChannel_ = -1;
    if (page_ >= pageCount()) page_ = pageCount() - 1;
    repaint();
}

void ExpanderEditor::captureCurToPerfSlot(int slot) {
    if (slot < 0 || slot >= 16) return;
    engine_.syncToSession(session_);
    std::string name = perfSet_.slots[static_cast<size_t>(slot)].projectName;
    if (name.empty()) name = perfSet_.name + "_P" + twoDigit(slot + 1);
    ProjectStore::saveFromSession(name, session_);
    session_.currentProjectName = name;
    perfSet_.slots[static_cast<size_t>(slot)].projectName = name;
    preloadPerformanceSet();
    savePerfSet();
    perfActiveSlot_ = slot;
}

void ExpanderEditor::stepPerformanceClock() {
    // Program change handling
    uint32_t pcSeq = engine_.programChangeSeq();
    if (pcSeq != perfLastPcSeq_) {
        perfLastPcSeq_ = pcSeq;
        if (perfSet_.midiProgramChange) {
            int pc = engine_.lastProgramChange();
            if (pc >= 0 && pc < 16) {
                if (!perfSet_.slots[static_cast<size_t>(pc)].projectName.empty()) queuePerfSlot(pc);
            }
        }
    }
    // clock reset
    uint32_t rseq = g_midiClock.resetSeq.load(std::memory_order_relaxed);
    if (rseq != perfLastClockResetSeq_) {
        perfLastClockResetSeq_ = rseq;
        perfTotalBeats_ = 0.0;
        perfSlotStartBeat_ = 0.0;
        perfLastClockTicks_ = static_cast<int64_t>(g_midiClock.tickCount.load(std::memory_order_relaxed));
        if (!perfQueue_.empty()) {
            double qBeats = 4.0;
            switch (perfSet_.quantize) {
                case PerfQuantize::Instant: qBeats = 0.0; break;
                case PerfQuantize::Beat1: qBeats = 1.0; break;
                case PerfQuantize::Bar1: qBeats = 4.0; break;
                case PerfQuantize::Bar2: qBeats = 8.0; break;
                case PerfQuantize::Bar4: qBeats = 16.0; break;
            }
            if (qBeats > 0.0) perfTargetLaunchBeat_ = qBeats;
        }
    }
    // advance beats
    if (g_midiClock.isActiveNow()) {
        int64_t tc = static_cast<int64_t>(g_midiClock.tickCount.load(std::memory_order_relaxed));
        if (perfLastClockTicks_ < 0) perfLastClockTicks_ = tc;
        int64_t delta = tc - perfLastClockTicks_;
        if (delta < 0) delta = 0;
        perfTotalBeats_ += static_cast<double>(delta) / 24.0;
        perfLastClockTicks_ = tc;
        perfLastTimerSec_ = 0.0;
    } else if (perfRunning_) {
        double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (perfLastTimerSec_ <= 0.0) perfLastTimerSec_ = now;
        double dt = now - perfLastTimerSec_;
        if (dt < 0) dt = 0;
        perfLastTimerSec_ = now;
        perfTotalBeats_ += dt * (std::clamp(session_.delayBpm, 20.0, 400.0) / 60.0);
    }
    // launch queued
    if (!perfQueue_.empty()) {
        bool doLaunch = false;
        if (perfSet_.quantize == PerfQuantize::Instant) doLaunch = true;
        else if (!perfRunning_ && !g_midiClock.isActiveNow()) doLaunch = true;
        else if (perfTotalBeats_ >= perfTargetLaunchBeat_ - 1e-4) doLaunch = true;
        if (doLaunch) launchPerfSlot(perfQueue_.front());
    }
    // follow actions (only when queue empty)
    if (perfQueue_.empty() && perfRunning_ && perfActiveSlot_ >= 0) {
        const PerfSlot& cur = perfSet_.slots[static_cast<size_t>(perfActiveSlot_)];
        if (cur.follow == PerfFollowAction::Next || cur.follow == PerfFollowAction::Wrap) {
            if (cur.lengthBars > 0 && (perfTotalBeats_ - perfSlotStartBeat_) / 4.0 >= cur.lengthBars) {
                int next = -1;
                if (cur.follow == PerfFollowAction::Next) {
                    for (int off = 1; off < 16; ++off) {
                        int idx = perfActiveSlot_ + off;
                        if (idx >= 16) break;
                        if (!perfSet_.slots[static_cast<size_t>(idx)].projectName.empty()) { next = idx; break; }
                    }
                } else {
                    for (int off = 1; off < 16; ++off) {
                        int idx = (perfActiveSlot_ + off) % 16;
                        if (!perfSet_.slots[static_cast<size_t>(idx)].projectName.empty()) { next = idx; break; }
                    }
                }
                if (next >= 0) launchPerfSlot(next);
            }
        }
    }
}

void ExpanderEditor::drawPerformanceView() {
    auto chamferBtn = [&](int x, int y, int w, int h, const juce::String& label, bool active, int action) {
        chamfer(x, y, w, h);
        if (active) {
            for (int yy = y + 1; yy < y + h - 1; ++yy) hline(x + 1, yy, w - 2);
            textInv(x + 4, y + 3, label);
        } else {
            text(x + 4, y + 3, label);
        }
        addHit(x, y, w, h, action, 0);
    };

    const int ty = 43;
    const int th = 13;
    juce::String setName = perfSet_.name;
    if (setName.length() > 8) setName = setName.substring(0, 8);
    chamferBtn(4, ty, 92, th, "SET:" + setName, false, H_PERF_SET_OPEN);
    chamferBtn(100, ty, 44, th, perfRunning_ ? "STOP" : "RUN", perfRunning_, H_PERF_RUN);
    const char* qLabels[] = {"INST", "1BT", "1BAR", "2BAR", "4BAR"};
    int qi = static_cast<int>(perfSet_.quantize);
    qi = std::clamp(qi, 0, 4);
    chamferBtn(148, ty, 52, th, juce::String("Q:") + qLabels[qi], false, H_PERF_QUANT);
    chamferBtn(204, ty, 74, th, juce::String("MIDI PC:") + (perfSet_.midiProgramChange ? "ON" : "OFF"), perfSet_.midiProgramChange, H_PERF_PC);
    const int bar = static_cast<int>(perfTotalBeats_) / 4 + 1;
    const int beat = static_cast<int>(perfTotalBeats_) % 4 + 1;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "CLK %.0f  B%d.%d", session_.delayBpm, bar, beat);
    text(282, ty + 3, buf);
    addHit(282, ty - 1, 56, 12, H_BPM, 0);

    const int pw = 112, ph = 48;
    for (int i = 0; i < 16; ++i) {
        const int col = i % 4, row = i / 4;
        const int px = 8 + col * 116;
        const int py = 63 + row * 52;
        const PerfSlot& sl = perfSet_.slots[static_cast<size_t>(i)];
        if (perfActiveSlot_ == i && !sl.projectName.empty()) {
            for (int yy = py + 1; yy < py + 13; ++yy) hline(px + 1, yy, pw - 2);
            chamfer(px, py, pw, ph);
            textInv(px + 4, py + 4, juce::String::formatted("%02d", i + 1) + " LIVE");
            const char* follow = (sl.follow == PerfFollowAction::Hold) ? "HOLD" : (sl.follow == PerfFollowAction::Next) ? "NEXT" : "LOOP";
            textInv(px + pw - 46, py + 4, juce::String(follow) + " " + juce::String(sl.lengthBars) + "B");
            juce::String name = sl.projectName;
            if (name.length() > 12) name = name.substring(0, 12);
            text(px + 4, py + 16, name);
            if (sl.lengthBars > 0) {
                double prog = std::clamp((perfTotalBeats_ - perfSlotStartBeat_) / (sl.lengthBars * 4.0), 0.0, 1.0);
                const int fill = static_cast<int>(prog * (pw - 4));
                for (int xx = 0; xx < fill; ++xx) fb_[static_cast<size_t>(py + ph - 4) * kVW + static_cast<size_t>(px + 2 + xx)] = false;
            }
        } else {
            chamfer(px, py, pw, ph);
            text(px + 4, py + 4, juce::String(i + 1));
            const char* follow = (sl.follow == PerfFollowAction::Hold) ? "HOLD" : (sl.follow == PerfFollowAction::Next) ? "NEXT" : "LOOP";
            text(px + 30, py + 4, juce::String(follow) + " " + juce::String(sl.lengthBars) + "B");
            juce::String name = sl.projectName.empty() ? juce::String("-- EMPTY --") : juce::String(sl.projectName);
            if (name.length() > 12) name = name.substring(0, 12);
            text(px + 4, py + 16, name);
        }
        if (perfCursor_ == i) {
            rect(px - 1, py - 1, pw + 2, ph + 2);
            rect(px, py, pw, ph);
        }
        int qIdx = -1;
        for (size_t q = 0; q < perfQueue_.size(); ++q) if (perfQueue_[q] == i) { qIdx = static_cast<int>(q); break; }
        if (qIdx >= 0) {
            if ((recTick_ / 4) % 2 == 0) rect(px - 2, py - 2, pw + 4, ph + 4);
            text(px + pw - 18, py + ph - 12, "Q" + juce::String(qIdx + 1));
        }
        addHit(px, py, pw, ph, H_PERF_PAD, i);
    }

    const int iy = 274;
    if (perfCursor_ >= 0 && perfCursor_ < 16) {
        const PerfSlot& sl = perfSet_.slots[static_cast<size_t>(perfCursor_)];
        text(6, iy + 1, "SELECTED PAD " + juce::String(perfCursor_ + 1) + ": " + (sl.projectName.empty() ? juce::String("EMPTY") : juce::String(sl.projectName)));
        chamferBtn(398, iy - 1, 74, 13, "? GUIDE", false, H_PERF_HELP);
        chamferBtn(6, iy + 18, 86, 15, "CAPTURE LIVE", false, H_PERF_CAP);
        chamferBtn(96, iy + 18, 86, 15, "ASSIGN PROJ", false, H_PERF_ASSIGN);
        chamferBtn(186, iy + 18, 74, 15, "CLEAR PAD", false, H_PERF_CLR);
        chamferBtn(264, iy + 18, 74, 15, "SAVE SET", false, H_PERF_SET_SAVE);
        const char* fLabels[] = {"HOLD", "NEXT", "LOOP"};
        int fi = static_cast<int>(sl.follow);
        fi = std::clamp(fi, 0, 2);
        chamferBtn(6, iy + 39, 92, 15, juce::String("FOLLOW:") + fLabels[fi], false, H_PERF_FOLLOW);
        chamferBtn(102, iy + 39, 62, 15, "BARS:" + juce::String(sl.lengthBars), false, H_PERF_LEN);
        if (!perfQueue_.empty()) chamferBtn(290, iy + 39, 52, 15, "CLR Q", false, H_PERF_CLR_Q);
        chamferBtn(168, iy + 39, 118, 15, "LOAD / MANAGE SETS", false, H_PERF_SET_OPEN);
    }
}

void ExpanderEditor::drawPerfHelpModal() {
    auto chamferBtn = [&](int x, int y, int w, int h, const juce::String& label, bool active, int action) {
        chamfer(x, y, w, h);
        if (active) {
            for (int yy = y + 1; yy < y + h - 1; ++yy) hline(x + 1, yy, w - 2);
            textInv(x + 4, y + 3, label);
        } else {
            text(x + 4, y + 3, label);
        }
        addHit(x, y, w, h, action, 0);
    };
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
    const int bx = 36, by = 40, bw = 408, bh = 280;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    clearBox(bx + 1, by + 1, bw - 2, bh - 2);
    text(bx + 6, by + 6, "PERFORMANCE MODE GUIDE");
    int y = by + 24;
    const char* lines[] = {
        "PADS 1-16: CLICK TO LAUNCH / SELECT",
        "CAPTURE LIVE: SAVE CURRENT -> PAD",
        "ASSIGN PROJ: PICK SAVED PROJECT",
        "QUANTIZE: INST/1BT/1BAR/2BAR/4BAR",
        "FOLLOW & BARS: HOLD/NEXT/LOOP + LEN",
        "MIDI PC: PROGRAM CHANGE LAUNCHES PAD",
        "KEYS: SPACE RUN  ARROWS MOVE  ENTER LAUNCH  F6 PERF"
    };
    for (int i = 0; i < 7; ++i) {
        text(bx + 6, y, lines[i]);
        y += 14;
    }
    chamferBtn(bx + bw - 74, by + bh - 18, 64, 13, "CLOSE", false, H_PERF_HELP);
}

void ExpanderEditor::refreshPerfSetList() {
    perfSetList_ = PerformanceSetStore::list();
    const int n = static_cast<int>(perfSetList_.size());
    if (n == 0) perfSetIndex_ = 0;
    else perfSetIndex_ = std::clamp(perfSetIndex_, 0, n - 1);
}

void ExpanderEditor::openPerfSetBrowser() {
    perfSetBrowser_ = true;
    perfSetMode_ = 0;
    perfSetIndex_ = 0;
    refreshPerfSetList();
    repaint();
}

void ExpanderEditor::closePerfSetBrowser() {
    perfSetBrowser_ = false;
    perfSetMode_ = 0;
    repaint();
}

void ExpanderEditor::loadPerfSetAt(int index) {
    if (index < 0 || index >= static_cast<int>(perfSetList_.size())) return;
    loadPerfSet(perfSetList_[static_cast<size_t>(index)]);
    closePerfSetBrowser();
}

void ExpanderEditor::savePerfSetNamed() {
    const std::string name = perfSetName_.isEmpty() ? std::string("PERF-01") : perfSetName_.toStdString();
    perfSet_.name = name;
    savePerfSet();
    session_.activePerfSetName = perfSet_.name;
    perfSetMode_ = 0;
    refreshPerfSetList();
    repaint();
}

void ExpanderEditor::deletePerfSetAt(int index) {
    if (index < 0 || index >= static_cast<int>(perfSetList_.size())) return;
    PerformanceSetStore::remove(perfSetList_[static_cast<size_t>(index)]);
    refreshPerfSetList();
    repaint();
}

void ExpanderEditor::drawPerfSetBrowser() {
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
    const int bx = 60, by = 45, bw = 360, bh = 270;
    shadow(bx, by, bw, bh);
    chamfer(bx, by, bw, bh);
    clearBox(bx + 1, by + 1, bw - 2, bh - 2);
    text(bx + 6, by + 6, perfSetMode_ == 1 ? "SAVE PERF SET" : "PERF SETS");
    if (perfSetMode_ == 1) {
        text(bx + 6, by + 22, "NAME:");
        text(bx + 40, by + 22, perfSetName_.isEmpty() ? "_" : perfSetName_);
        text(bx + 6, by + 40, "ENTER=SAVE  ESC=CANCEL");
    } else {
        const int n = static_cast<int>(perfSetList_.size());
        if (n == 0) {
            text(bx + 6, by + 22, "(no sets)");
        } else {
            const int maxShow = 9;
            const int start = std::clamp(perfSetIndex_ - maxShow / 2, 0, std::max(0, n - maxShow));
            for (int r = 0; r < maxShow && start + r < n; ++r) {
                const int idx = start + r;
                const int ly = by + 20 + r * 12;
                if (idx == perfSetIndex_) {
                    for (int yy = ly - 1; yy < ly + 10; ++yy) hline(bx + 4, yy, bw - 8);
                    textInv(bx + 8, ly, perfSetList_[static_cast<size_t>(idx)]);
                } else {
                    text(bx + 8, ly, perfSetList_[static_cast<size_t>(idx)]);
                }
                addHit(bx + 4, ly - 1, bw - 8, 11, H_PERF_SET_LOAD, idx);
            }
        }
        int px = bx + bw - 134;
        const int py = by + 4, ph = 9;
        auto pill = [&](const char* label, int action) {
            const int w = static_cast<int>(std::strlen(label)) * 6 + 8;
            chamfer(px, py, w, ph);
            text(px + 4, py + 1, label);
            addHit(px, py, w, ph, action, 0);
            px += w + 4;
        };
        pill("[NEW]", H_PERF_SET_NEW);
        pill("[SAVE]", H_PERF_SET_SAVE);
        pill("[DEL]", H_PERF_SET_DEL);
    }
    text(bx + 6, by + bh - 12, "UP/DN ENTER=LOAD  DEL=DEL  ESC=CLOSE");
}

void ExpanderEditor::debugAssignPerfSlot(int slot, const std::string& projectName, PerfQuantize q, PerfFollowAction f, int bars) {
    if (slot < 0 || slot >= 16) return;
    perfSet_.slots[static_cast<size_t>(slot)].projectName = projectName;
    perfSet_.slots[static_cast<size_t>(slot)].follow = f;
    perfSet_.slots[static_cast<size_t>(slot)].lengthBars = std::clamp(bars, 1, 32);
    perfSet_.quantize = q;
    preloadPerformanceSet();
}

}  // namespace expander
