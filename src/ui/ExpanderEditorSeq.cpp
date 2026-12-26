#include "ExpanderEditor.h"

#include <algorithm>

namespace expander {

namespace {
const char* noteName(int pitch) {
    static const char* names[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return names[pitch % 12];
}
bool isBlack(int pitch) { int m = pitch % 12; return m==1||m==3||m==6||m==8||m==10; }
}

void ExpanderEditor::drawSequencerView() {
    clearBox(0, 40, kVW, 297);

    const int bodyY = 40;
    const int basePitch = seqOctave_ * 12;

    auto& pat = engine_.trackPattern(selectedChannel_);

    // Sub-bar
    {
        juce::String trk = "TRK: T" + juce::String(selectedChannel_ + 1);
        chamfer(4, bodyY, 62, 16);
        text(8, bodyY + 5, trk);
        addHit(4, bodyY, 62, 16, H_SEQ_TRK, 0);

        int x = 72;
        for (int i = 0; i < 4; ++i) {
            juce::String lbl = juce::String(i + 1);
            chamfer(x, bodyY, 20, 16);
            if (i == seqPage_) {
                for (int yy = bodyY + 1; yy < bodyY + 15; ++yy) hline(x + 1, yy, 18);
                textInv(x + 7, bodyY + 5, lbl);
            } else {
                text(x + 7, bodyY + 5, lbl);
            }
            addHit(x, bodyY, 20, 16, H_SEQ_PAGE, i);
            x += 24;
        }

        juce::String len = "LEN:" + juce::String(pat.numSteps);
        chamfer(172, bodyY, 56, 16);
        text(176, bodyY + 5, len);
        addHit(172, bodyY, 56, 16, H_SEQ_LEN, 0);

        chamfer(244, bodyY, 16, 16);
        text(249, bodyY + 5, "<");
        addHit(244, bodyY, 16, 16, H_SEQ_OCT_DN, 0);
        text(264, bodyY + 5, "OCT:C" + juce::String(basePitch / 12 - 1));
        chamfer(312, bodyY, 16, 16);
        text(317, bodyY + 5, ">");
        addHit(312, bodyY, 16, 16, H_SEQ_OCT_UP, 0);

        juce::String play = engine_.isSequencerPlaying() ? "STOP" : "PLAY";
        chamfer(338, bodyY, 44, 16);
        if (engine_.isSequencerPlaying()) {
            for (int yy = bodyY + 1; yy < bodyY + 15; ++yy) hline(339, yy, 42);
            textInv(344, bodyY + 5, "STOP");
        } else {
            text(344, bodyY + 5, "PLAY");
        }
        addHit(338, bodyY, 44, 16, H_SEQ_PLAY, 0);

        chamfer(388, bodyY, 42, 16);
        text(393, bodyY + 5, "CLEAR");
        addHit(388, bodyY, 42, 16, H_SEQ_CLEAR, 0);

        chamfer(434, bodyY, 42, 16);
        text(439, bodyY + 5, "DUPL");
        addHit(434, bodyY, 42, 16, H_SEQ_DUPL, 0);
    }

    // Main grid
    const int gy = 62;
    const int rowH = 16;
    const int colW = 27;
    const int rulerX = 4;
    const int rulerW = 28;
    const int gridX = 38;

    // Piano ruler
    for (int r = 0; r < 13; ++r) {
        int pitch = basePitch + r;
        int ry = gy + (12 - r) * rowH;
        if (isBlack(pitch)) {
            chamfer(rulerX, ry, rulerW, rowH);
            for (int yy = ry + 1; yy < ry + rowH - 1; ++yy) hline(rulerX + 1, yy, rulerW - 2);
            textInv(rulerX + 2, ry + 5, juce::String(noteName(pitch)) + juce::String(pitch / 12 - 1));
        } else {
            chamfer(rulerX, ry, rulerW, rowH);
            text(rulerX + 2, ry + 5, juce::String(noteName(pitch)) + juce::String(pitch / 12 - 1));
        }
        addHit(rulerX, ry, rulerW, rowH, H_SEQ_KEY, pitch);
    }

    // Time columns
    for (int col = 0; col < 16; ++col) {
        int step = seqPage_ * 16 + col;
        int cx = gridX + col * colW;
        // beat boundary dotted vertical
        if (col % 4 == 0) {
            for (int yy = gy; yy < gy + 13 * rowH; yy += 2) px(cx - 1, yy);
        }
        for (int r = 0; r < 13; ++r) {
            int pitch = basePitch + r;
            int ry = gy + (12 - r) * rowH;
            if (step >= pat.numSteps) {
                dither(cx, ry, colW, rowH, 3);
            } else {
                hline(cx, ry + rowH - 1, colW);
            }
            addHit(cx, ry, colW, rowH, H_SEQ_CELL, (step << 8) | pitch);
        }
    }

    // Active notes
    int pageStart = seqPage_ * 16;
    int pageEnd = pageStart + 16;
    for (const auto& n : pat.notes) {
        if (!n.active) continue;
        if (n.step >= pageEnd || n.step + n.length <= pageStart) continue;
        int pitch = n.note;
        if (pitch < basePitch || pitch > basePitch + 12) continue;
        int r = pitch - basePitch;
        int ry = gy + (12 - r) * rowH;
        int drawStep = std::max(pageStart, static_cast<int>(n.step)) - pageStart;
        int visibleLen = std::min(pageEnd, static_cast<int>(n.step) + n.length) - (pageStart + drawStep);
        int cx = gridX + drawStep * colW;
        int w = visibleLen * colW - 2;
        if (w < 6) w = 6;
        clearBox(cx + 1, ry + 1, w, rowH - 2);
        chamfer(cx + 1, ry + 1, w, rowH - 2);
        for (int yy = ry + 2; yy < ry + rowH - 3; ++yy) hline(cx + 2, yy, w - 2);
        juce::String lbl = juce::String(noteName(pitch));
        if (n.accent) lbl += " A";
        if (n.slide) lbl += " S";
        if (w >= 14) textInv(cx + 4, ry + 4, lbl);
        if (seqSelectedStep_ == n.step && seqSelectedPitch_ == pitch) {
            rect(cx, ry, w + 2, rowH);
        }
    }

    // Grid cursor
    if (seqCursorStep_ / 16 == seqPage_) {
        int pitch = seqCursorPitch_;
        if (pitch >= basePitch && pitch <= basePitch + 12) {
            int r = pitch - basePitch;
            int ry = gy + (12 - r) * rowH;
            int cx = gridX + (seqCursorStep_ % 16) * colW;
            rect(cx + 1, ry + 1, colW - 2, rowH - 2);
        }
    }

    // Playhead
    if (engine_.isSequencerPlaying()) {
        int curStep = engine_.sequencerCurrentStep(selectedChannel_);
        if (curStep / 16 == seqPage_) {
            int x = gridX + (curStep % 16) * colW + 13;
            vline(x, gy, 13 * rowH);
        }
    }

    // Bottom inspector
    chamfer(4, 282, 472, 50);
    if (seqSelectedStep_ >= 0 && seqSelectedPitch_ >= 0) {
        // find selected note
        int len = seqDefaultLen_;
        int vel = seqDefaultVel_;
        for (const auto& n : pat.notes) {
            if (n.active && n.step == seqSelectedStep_ && n.note == seqSelectedPitch_) {
                len = n.length; vel = n.velocity; break;
            }
        }
        // find selected note accent/slide
        bool acc = seqDefaultAcc_, sld = seqDefaultSld_;
        for (const auto& nn : pat.notes) if (nn.active && nn.step == seqSelectedStep_ && nn.note == seqSelectedPitch_) { acc = nn.accent; sld = nn.slide; break; }
        juce::String s = "NOTE: " + juce::String(noteName(seqSelectedPitch_)) + juce::String(seqSelectedPitch_ / 12 - 1) +
                         " (" + juce::String(seqSelectedPitch_) + ")" +
                         "  STEP: " + juce::String(seqSelectedStep_ + 1) +
                         "  LEN: " + juce::String(len) +
                         "  VEL: " + juce::String(vel) +
                         "  ACC:" + juce::String(acc ? "ON" : "OFF") +
                         " SLD:" + juce::String(sld ? "ON" : "OFF");
        text(8, 286, s);
    } else {
        juce::String s = "TRK " + juce::String(selectedChannel_ + 1) + ": " + juce::String(pat.numSteps) +
                         " STEPS  " + juce::String(pat.activeNoteCount()) +
                         " NOTES  (CLICK GRID TO ADD/REMOVE NOTES, SPACE TO PLAY)";
        text(8, 286, s);
    }
    chamfer(8, 306, 40, 16);
    text(12, 311, "LEN -");
    addHit(8, 306, 40, 16, H_SEQ_LEN_DEC, 0);
    chamfer(52, 306, 40, 16);
    text(56, 311, "LEN +");
    addHit(52, 306, 40, 16, H_SEQ_LEN_INC, 0);
    chamfer(96, 306, 52, 16);
    text(100, 311, "VEL -10");
    addHit(96, 306, 52, 16, H_SEQ_VEL_DEC, 0);
    chamfer(152, 306, 52, 16);
    text(156, 311, "VEL +10");
    addHit(152, 306, 52, 16, H_SEQ_VEL_INC, 0);
    bool accOn = seqDefaultAcc_, sldOn = seqDefaultSld_;
    for (const auto& nn : pat.notes) if (nn.active && nn.step == seqSelectedStep_ && nn.note == seqSelectedPitch_) { accOn = nn.accent; sldOn = nn.slide; break; }
    chamfer(208, 306, 40, 16);
    if (accOn) { for (int yy = 307; yy < 321; ++yy) hline(209, yy, 38); textInv(212, 311, "ACC"); } else text(212, 311, "ACC");
    addHit(208, 306, 40, 16, H_SEQ_NOTE_ACC, 0);
    chamfer(252, 306, 40, 16);
    if (sldOn) { for (int yy = 307; yy < 321; ++yy) hline(253, yy, 38); textInv(256, 311, "SLD"); } else text(256, 311, "SLD");
    addHit(252, 306, 40, 16, H_SEQ_NOTE_SLD, 0);
    chamfer(296, 306, 64, 16);
    text(300, 311, "DEL NOTE");
    addHit(296, 306, 64, 16, H_SEQ_DEL_NOTE, 0);
    chamfer(364, 306, 54, 16);
    text(368, 311, "PAT-OCT");
    addHit(364, 306, 54, 16, H_SEQ_PAT_OCT_DN, 0);
    chamfer(422, 306, 50, 16);
    text(426, 311, "PAT+OCT");
    addHit(422, 306, 50, 16, H_SEQ_PAT_OCT_UP, 0);
}

void ExpanderEditor::syncSeqOctaveForTrack(int ch) {
    seqSelectedStep_ = -1;
    seqSelectedPitch_ = -1;
    seqSelectedNoteIdx_ = -1;
    if (ch < 0 || ch >= kNumChannels) ch = 0;
    seqOctave_ = std::clamp(seqOctavePerTrack_[static_cast<size_t>(ch)], 0, 9);
    const auto& pat = engine_.trackPattern(ch);
    bool anyVisible = false;
    int minNote = 127;
    bool hasNotes = false;
    for (const auto& n : pat.notes) {
        if (!n.active) continue;
        hasNotes = true;
        if (n.note < minNote) minNote = n.note;
        if (n.note >= seqOctave_ * 12 && n.note <= seqOctave_ * 12 + 12) anyVisible = true;
    }
    if (hasNotes && !anyVisible) {
        seqOctave_ = std::clamp(minNote / 12, 0, 9);
        seqOctavePerTrack_[static_cast<size_t>(ch)] = seqOctave_;
    }
    if (seqCursorPitch_ < seqOctave_ * 12 || seqCursorPitch_ > seqOctave_ * 12 + 12) {
        seqCursorPitch_ = std::clamp(seqCursorPitch_, seqOctave_ * 12, seqOctave_ * 12 + 12);
    }
}

}  // namespace expander
