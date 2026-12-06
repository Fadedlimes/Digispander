#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

#include "AudioEngine.h"
#include "AudioBackend.h"
#include "MidiInputRouter.h"
#include "MidiRingBuffer.h"
#include "Session.h"
#include "ExpanderEditor.h"
#include "SessionRecorder.h"

namespace expander {

class ExpanderWindow : public juce::DocumentWindow {
public:
    ExpanderWindow(const juce::String& name, juce::Colour backgroundColour,
                   int buttonFlags)
        : DocumentWindow(name, backgroundColour, buttonFlags) {}
    void closeButtonPressed() override {
        if (auto* app = juce::JUCEApplication::getInstance())
            app->systemRequestedQuit();
    }
};

class ExpanderApp : public juce::JUCEApplication {
public:
    ExpanderApp();
    ~ExpanderApp() override;

    const juce::String getApplicationName() override { return "Digispander"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String& commandLine) override;
    void shutdown() override;
    void systemRequestedQuit() override;

    static ExpanderApp* getInstance();

    AudioEngine& engine() { return engine_; }
    Session& session() { return session_; }
    AudioBackend& audio() { return *audio_; }
    MidiInputRouter& midiIn() { return midiIn_; }
    MidiRingBuffer& midi() { return midi_; }

private:
    void applySession();
    juce::File sessionFile();

    AudioEngine engine_;
    MidiRingBuffer midi_{4096};
    std::unique_ptr<AudioBackend> audio_;
    MidiInputRouter midiIn_;
    Session session_;
    std::unique_ptr<SessionRecorder> recorder_;
    std::unique_ptr<ExpanderEditor> editor_;
    std::unique_ptr<juce::DocumentWindow> mainWindow_;
};

}  // namespace expander