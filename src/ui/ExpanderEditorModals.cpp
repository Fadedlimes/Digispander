#include "ExpanderEditor.h"
#include "ExpanderEditorInternal.h"

#include "PresetStore.h"
#include "MidiInputRouter.h"
#include "viz/VizRegistry.h"
#include "strata/StrataModule.h"
#include "strata/WavetableBank.h"
#include "SessionRecorder.h"
#include "PopupLayout.h"
#include "ParameterMap.h"
#include "ModuleRegistry.h"
#include "Delay.h"
#include "TrackInsert.h"

#include <filesystem>

using namespace expander::detail;

namespace expander {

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
            if (v < 0.0f) v = static_cast<float>(session_.channelArp[static_cast<size_t>(selectedChannel_)][static_cast<size_t>(i)]);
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
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
    T(bx+9,by+8,"PALETTE",true);
    T(bx+9,by+18,"ESC:CLOSE  SWAP:BG<->FG",true);
    T(bx+10,by+36,"<",true);
    juce::String name = (session_.palette>=16) ? "16:CUSTOM" : juce::String(session_.palette);
    T(bx+24,by+36,name,true);
    T(bx+120,by+36,">",true);
    addHit(bx+6,by+32,20,20,H_PAL,-2);
    addHit(bx+110,by+32,20,20,H_PAL,-3);
    T(bx+10,by+56, "BG " + juce::String(session_.customBg.c_str()), editingHexTarget_==1);
    T(bx+10,by+66, "FG " + juce::String(session_.customFg.c_str()), editingHexTarget_==2);
    addHit(bx+6,by+52,120,12,H_PAL,-5);
    addHit(bx+6,by+62,120,12,H_PAL,-6);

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
        R(sx,sy,sw,sh,false);
        int fillW = (*vals[i])*sw/255;
        R(sx,sy,fillW,sh,true);
        T(sx+sw+6,ry,juce::String(*vals[i]),true);
        addHit(sx,sy,sw,sh,H_PAL,i);
    }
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
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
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
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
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
    if (scroll > 0) T(bx + bw - 20, by + 26, "^", true);
    if (scroll + rows < n) T(bx + bw - 20, by + bh - 40, "v", true);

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
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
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
                    R(bx + 4, ly - 1, bw - 8, 11, true);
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
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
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
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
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
        addHit(lx - 2, ly - 2, 168, 14, H_MAP_SLOT, i);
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
    T(bx + bw - 52, by + bh - 14, "[CLOSE]", true);
    addHit(bx + bw - 56, by + bh - 16, 48, 14, H_MAP, 0);
    T(bx + 9, by + bh - 14, mapLearn_ ? "TURN KNOB TO BIND  ESC" : "UP/DN SLOT  SPACE LEARN  ESC", true);
}

bool ExpanderEditor::tryOpenChoicePopup(int tab, int slot, int ax, int ay, int aw, int ah) {
    std::vector<juce::String> labels;
    int sel = 0;
    const int ch = selectedChannel_;
    if (tab == 0) {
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
    } else if (tab == 1) {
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
    } else if (tab == 2) {
        const int sub = slot % 8;
        if (sub == 0) {
            if (slot % 8 != 0) return false;
            static const char* tn[8] = {"GAIN", "LOW", "MID", "HIGH", "DRIVE", "DLY", "REV", "PAN"};
            const Module* m = engine_.module(ch);
            for (int d = 0; d <= 24; ++d) {
                if (d <= 0) labels.push_back("OFF");
                else if (d <= 16) { const int s = d - 1; const char* nm = (m && s < m->numParams()) ? m->params()[s].name : "?"; labels.push_back(juce::String("S:") + nm); }
                else labels.push_back(juce::String("T:") + tn[d - 17]);
            }
            sel = std::clamp(engine_.lfoTargetDest(ch, slot / 8), 0, 24);
        } else if (sub == 1) {
            static const char* w7[7] = {"TRI", "SIN", "SQR", "SAW", "RMP", "EXP", "RND"};
            for (int i = 0; i < 7; ++i) labels.push_back(juce::String(w7[i]));
            float v = engine_.lfoMirror(ch, slot);
            if (v < 0.0f) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
            sel = choiceIndex(7, v);
        } else if (sub == 3) {
            static const char* m8[8] = {"FREE", "x0.25", "x0.5", "x1", "x2", "x4", "x8", "x16"};
            for (int i = 0; i < 8; ++i) labels.push_back(juce::String(m8[i]));
            float v = engine_.lfoMirror(ch, slot);
            if (v < 0.0f) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
            sel = choiceIndex(8, v);
        } else if (sub == 6) {
            static const char* mo4[4] = {"FREE", "TRIG", "HOLD", "ONE"};
            for (int i = 0; i < 4; ++i) labels.push_back(juce::String(mo4[i]));
            float v = engine_.lfoMirror(ch, slot);
            if (v < 0.0f) v = static_cast<float>(session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)]);
            sel = choiceIndex(4, v);
        } else return false;
    } else if (tab == 3 && slot == 0) {
        for (int i = 0; i < 12; ++i) labels.push_back(kDelayDivisions[i].label);
        float v = engine_.masterMirror(0);
        if (v < 0.0f) v = 0.5f;
        sel = choiceIndex(12, v);
    } else if (tab == 3 && slot == 8) {
        const int maxSide = session_.profile.activeChannels;
        auto scs = [&](int src) -> juce::String {
            if (src <= 0) return "MAIN";
            if (src <= 16) { if (src > maxSide) src = maxSide; return "TRK" + juce::String(src); }
            int c = src - 16; if (c > maxSide) c = maxSide; return "CH" + juce::String(c);
        };
        for (int s = 0; s <= 32; ++s) labels.push_back(scs(s));
        sel = std::clamp(engine_.masterScSource(), 0, 32);
    } else if (tab == 5) {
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
    } else if (tab == 6) {
        const int trk = selectedTrack_;
        const int insT = engine_.trackInsertType(trk);
        auto specs = TrackInsert::paramSpecs(insT);
        if (slot < 0) {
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
    } else if (tab == 7) {
        const int nTrk = std::max(1, session_.profile.activeChannels);
        for (int t = 0; t < nTrk; ++t)
            labels.push_back("TRK " + juce::String(t + 1));
        sel = selectedTrack_;
        if (sel < 0 || sel >= nTrk) sel = 0;
    } else if (tab == 8) {
        for (int i = 0; i < 32; ++i) labels.push_back(juce::String(i + 1) + "B");
        sel = std::clamp(perfSet_.slots[static_cast<size_t>(perfCursor_)].lengthBars - 1, 0, 31);
    } else if (tab == 10) {
        const char* modes[5] = {"DT2 [16]", "ST [12]", "DT1 [8]", "DN1 [4]", "GEN [16]"};
        for (int i = 0; i < 5; ++i) labels.push_back(modes[i]);
        sel = static_cast<int>(session_.profile.mode);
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
        case 0:
            engine_.setChannelParam(ch, slot, v);
            engine_.setParamMirror(ch, slot, v);
            if (slot >= 0 && slot < 16) session_.channelParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = v;
            if (slot == 0 && idx == choicePopup_.numItems - 1) {
                const Module* m = engine_.module(ch);
                if (m && std::string(m->id()) == "strata") openStrataUserModal();
            }
            break;
        case 1:
            engine_.setChannelArpParam(ch, slot, v);
            session_.channelArp[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = v;
            break;
        case 2:
            if (slot % 8 == 0) {
                engine_.setChannelLfoParam(ch, slot, static_cast<double>(idx + 0.5) / 25.0);
                session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = static_cast<float>(idx + 0.5) / 25.0f;
            } else {
                engine_.setChannelLfoParam(ch, slot, static_cast<double>(idx + 0.5) / static_cast<double>(N));
                session_.channelLfo[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = static_cast<float>(idx + 0.5) / static_cast<float>(N);
            }
            break;
        case 3:
            if (slot == 0) {
                engine_.setDelayDivision(kDelayDivisions[idx].beats);
                session_.delayDivision = kDelayDivisions[idx].beats;
            } else {
                engine_.setMasterFxParam(slot, static_cast<double>(idx) / 32.0);
            }
            break;
        case 4: {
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
                if (chosenId == "strata" && !session_.strataUserWav.empty())
                    installStrataUserLibrary(ch);
            }
            break;
        }
        case 5: {
            engine_.setChannelConfigParam(ch, slot, static_cast<double>(idx + 0.5) / N);
            engine_.setConfigMirror(ch, slot, static_cast<float>(idx + 0.5) / N);
            if (slot >= 0 && slot < 8) session_.channelConfigParam[static_cast<size_t>(ch)][static_cast<size_t>(slot)] = static_cast<float>(idx + 0.5) / N;
            break;
        }
        case 6: {
            const int ch = choicePopup_.channel;
            if (choicePopup_.absSlot < 0) {
                engine_.setTrackInsertType(ch, idx);
                session_.trackInsertType[static_cast<size_t>(ch)] = idx;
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
        case 7: {
            const int nTrk = std::max(1, session_.profile.activeChannels);
            if (idx >= 0 && idx < nTrk) {
                selectedTrack_ = idx;
                engine_.setFocusTrack(selectedTrack_);
            }
            break;
        }
                case 8: {
            perfSet_.slots[static_cast<size_t>(perfCursor_)].lengthBars = std::clamp(idx + 1, 1, 32);
            savePerfSet();
            break;
        }
default: break;
    }
    if (choicePopup_.tab == 10) {
        DeviceMode dm = static_cast<DeviceMode>(std::clamp(idx, 0, 4));
        session_.profile = DeviceProfile::forMode(dm);
        engine_.setProfile(session_.profile);
        choicePopup_.open = false;
        repaint();
        return;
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
    strataUserCurrentDir_ = session_.wavetablesDir;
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
        if (hasParent) {
            strataUserFiles_.insert(strataUserFiles_.begin(), curPath.parent_path().string());
            strataUserIsDir_.insert(strataUserIsDir_.begin(), 1);
        }
        std::vector<size_t> order(strataUserFiles_.size());
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            if (strataUserIsDir_[a] != strataUserIsDir_[b]) return strataUserIsDir_[a] > strataUserIsDir_[b];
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
    addHit(0, 0, kVW, kVH, H_POPUP, 0);
    const int cols = choicePopup_.cols, colW = choicePopup_.colW, rowH = choicePopup_.rowH;
    const int rows = (choicePopup_.numItems + cols - 1) / cols;
    for (int c = 1; c < cols; ++c) vline(px + c * colW, py, ph);
    for (int r = 1; r < rows; ++r) hline(px, py + r * rowH, pw);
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
            if (self) { this->px(ix + 2, iy + 2); this->px(ix + 3, iy + 2); }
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
    addHit(0, 0, kVW, kVH, H_MODAL_BG, 0);
    T(bx + 8, by + 6, "STRATA USER WAVETABLES", true);
    R(bx + bw - 22, by + 4, 14, 12, false);
    T(bx + bw - 18, by + 6, "X", true);
    addHit(bx + bw - 22, by + 4, 14, 12, H_STRATA_USER_CLOSE, 0);
    T(bx + 8, by + 17, "SELECT .WAV, THEN [AUDITION] OR [LOAD]", true);

    juce::String dirLabel = session_.wavetablesDir.empty()
                                ? juce::String("NO FOLDER SET")
                                : juce::String(session_.wavetablesDir);
    if (dirLabel.length() > 44) dirLabel = dirLabel.substring(dirLabel.length() - 44);
    T(bx + 8, by + 28, juce::String("WT DIR: ") + dirLabel, true);
    R(bx + bw - 56, by + 26, 46, 12, false);
    T(bx + bw - 52, by + 28, "[DIR]", true);
    addHit(bx + bw - 56, by + 26, 46, 12, H_STRATA_USER_DIR, 0);
    hline(bx + 6, by + 41, bw - 12);

    T(bx + 8, by + 45, "FILES", true);
    T(bx + 186, by + 45, "PREVIEW", true);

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

    vline(bx + 180, by + 60, 202);

    const int px0 = bx + 186;
    const int py0 = by + 60;
    const int pw = bw - 186 - 10;
    const int ph = 172;
    R(px0 - 2, py0 - 2, 2, ph, true);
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
    T(px0, py0 + ph + 6,
      strataUserPreview_.empty() ? juce::String("(none)") : juce::String(strataUserPreview_.c_str()),
      true);
    T(px0, py0 + ph + 18,
      strataUserAuditionTicks_ > 0 ? juce::String("AUDITIONING (note 60) ...")
                                   : juce::String("select a file, then [AUDITION] or [LOAD]"),
      true);

    hline(bx + 6, by + 262, bw - 12);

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

}  // namespace expander
