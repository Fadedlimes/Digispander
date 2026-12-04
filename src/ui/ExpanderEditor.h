#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

#include "AudioEngine.h"
#include "Session.h"
#include "AudioBackend.h"
#include "MidiInputRouter.h"
#include "MidiRingBuffer.h"
#include "Module.h"

namespace expander {

// Minimal 1-bit monochrome pixel-art prototype UI. Integer-scaled crisp canvas,
// dark background + single foreground colour with inverted highlight bars.
class ExpanderEditor : public juce::Component,
                       private juce::Timer {
public:
    ExpanderEditor(AudioEngine& engine, Session& session, MidiRingBuffer& midi,
                   AudioBackend& audio, MidiInputRouter& midiIn);
    ~ExpanderEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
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
    void present(juce::Graphics& g);

    // Reactive widgets.
    void drawWidget(WidgetHint hint, int x, int y, int w, int h, float v, int paramIndex);
    void drawPdCurve(int x, int y, int w, int h, int type, double amount);
    void drawChoiceLabel(int x, int y, int w, int h, const juce::String& label);
    juce::String choiceLabel(const ParamSpec& ps, float v) const;
    juce::String valueReadout(const ParamSpec& ps, float v) const;

    // Coordinate un-projection.
    int vx(int windowX) const;
    int vy(int windowY) const;

    // Top-bar hit targets (virtual rects filled during paint).
    struct Hit { int x, y, w, h; int action; int arg; };
    std::vector<Hit> hits_;
    void addHit(int x, int y, int w, int h, int action, int arg);
    void handleHit(int action, int arg);
    int pageCount() const;   // 3 when the channel module supports the arpeggiator, else 2
    void cyclePage(int dir);
    void drawPresetBrowser();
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

    AudioEngine& engine_;
    Session& session_;
    MidiRingBuffer& midi_;
    AudioBackend& audio_;
    MidiInputRouter& midiIn_;

    static constexpr int kVW = 480;
    static constexpr int kVH = 360;
    std::vector<bool> fb_;
    juce::Image img_;  // pre-allocated 320x240 RGB, reused every frame
    int scale_ = 2;
    int destW_ = 960, destH_ = 720;  // largest centered 4:3 rect inside bounds
    int ox_ = 0, oy_ = 0;

    // UI state
    int selectedChannel_ = 0;
    int page_ = 0;
    int masterPage_ = 0;  // MASTER tab: 0 = delay/reverb/comp, 1 = sidechain/comp
    int selectedTrack_ = 0;
    int midiRx_ = 0;  // 0 = omni
    bool usbSend_ = true;
    int tab_ = 0;     // 0 TRACKS, 1 SYNTH, 2 TRK FX, 3 MASTER
    bool ccFocusScreen_ = true;  // CC:SCRN (true) vs CC:SYNT (false)
    bool flw_ = false;           // FLW auto-follow channel (default OFF)
    bool help_ = false;          // keybind legend overlay
    int lastFlwChannel_ = -1;
    int tracksFocus_ = 0;        // highlighted tile in TRACKS grid
    int focusLevel_ = 0;         // 0 = tab bar, 1 = page grid
    int gridRow_ = 0;            // grid cursor row (SYNTH/TRK/MASTER)
    int gridCol_ = 0;            // grid cursor col

    int dragParam_ = -1;
    int dragKind_ = 0;  // 0 none, 1 param, 2 fx, 3 master

    // Track hotkeys (1-8, double-tap = upper bank 9-16).
    int trackBank_ = 0;
    int lastHotkey_ = -1;
    int hotkeyCountdown_ = 0;
    // Auto-switch SYNTH page when a Page A/B CC lands on the shown channel.
    unsigned int lastSynthCcSeq_ = 0;

    // Preset browser overlay.
    bool presetBrowser_ = false;
    int presetMode_ = 0;  // 0 = browse, 1 = save-name entry
    std::vector<std::string> presetList_;
    int presetIndex_ = 0;
    juce::String presetName_;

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

    unsigned int lastNoteOn_ = 0;
    unsigned int lastCc_ = 0;
    float noteFlash_ = 0.0f;

    enum HitAction {
        H_NONE = 0, H_CH, H_RX, H_MODULE, H_PAGE, H_USB, H_TAB, H_TRACK,
        H_PARAM, H_FX, H_MASTER, H_CCBANK, H_CCFOCUS, H_FLW, H_HELP, H_TRACKSELECT,
        H_MASTERPAGE, H_PRS, H_PRSLOAD, H_PRSSAVE, H_PRSDEL, H_IO, H_IOLOAD, H_PAL, H_DEVICE, H_MAP
    };
};

}  // namespace expander