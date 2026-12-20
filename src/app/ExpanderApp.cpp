#include "ExpanderApp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

#include "ModuleRegistry.h"
#include "ModulePlugin.h"
#include "RegisterModules.h"
#include "SessionJson.h"
#include "JuceAudioIO.h"
#include "strata/StrataModule.h"
#include "strata/WavetableBank.h"
#if (defined(__unix__) && !defined(__APPLE__))
#include "JackAudioIO.h"
#endif

namespace expander {

namespace {
ExpanderApp* g_instance = nullptr;
}

ExpanderApp::ExpanderApp() = default;
ExpanderApp::~ExpanderApp() = default;

ExpanderApp* ExpanderApp::getInstance() { return g_instance; }

juce::File ExpanderApp::sessionFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("expander")
        .getChildFile("session.json");
}

void ExpanderApp::applySession() {
    for (int c = 0; c < kNumChannels; ++c) {
        const std::string& want = session_.channelModule[static_cast<size_t>(c)];
        Module* cur = engine_.module(c);
        if (cur == nullptr || want != cur->id()) {
            auto mod = createModule(want);
            if (mod != nullptr) {
                engine_.setModule(c, std::move(mod));
            }
        }
        for (int i = 0; i < 16; ++i) {
            engine_.setChannelParam(c, i,
                                    session_.channelParam[static_cast<size_t>(c)]
                                        [static_cast<size_t>(i)]);
        }
        for (int i = 0; i < 8; ++i) {
            engine_.setChannelArpParam(c, i,
                                       session_.channelArp[static_cast<size_t>(c)]
                                           [static_cast<size_t>(i)]);
        }
for (int i = 0; i < 16; ++i) {
            engine_.setChannelLfoParam(c, i,
                                    session_.channelLfo[static_cast<size_t>(c)]
                                        [static_cast<size_t>(i)]);
        }
        for (int i = 0; i < 8; ++i) {
            engine_.setChannelConfigParam(c, i,
                                         session_.channelConfigParam[static_cast<size_t>(c)]
                                             [static_cast<size_t>(i)]);
            engine_.setConfigMirror(c, i, static_cast<float>(session_.channelConfigParam[static_cast<size_t>(c)][static_cast<size_t>(i)]));
        }
        for (int i = 0; i < 16; ++i) {
            const int cc = session_.customCcMap[static_cast<size_t>(c)][static_cast<size_t>(i)];
            if (cc >= 0) engine_.setSlotCc(c, i, cc);
        }
        engine_.setChannelGain(c, session_.channelGain[static_cast<size_t>(c)]);
        engine_.setChannelPan(c, session_.channelPan[static_cast<size_t>(c)]);
        engine_.setChannelSendDelay(c, session_.channelSendDelay[static_cast<size_t>(c)]);
        engine_.setChannelSendReverb(c, session_.channelSendReverb[static_cast<size_t>(c)]);
    }

    for (int t = 0; t < kNumTracks; ++t) {
        // setTrackFxParam seeds both the DSP and the per-track mirror (trackMirror_).
        engine_.setFocusTrack(t);
        const double tv[8] = {
            session_.trackGain[static_cast<size_t>(t)] / 2.0,
            (session_.trackLow[static_cast<size_t>(t)] + 24.0) / 48.0,
            (session_.trackMid[static_cast<size_t>(t)] + 24.0) / 48.0,
            (session_.trackHigh[static_cast<size_t>(t)] + 24.0) / 48.0,
            session_.trackDrive[static_cast<size_t>(t)],
            session_.trackSendDelay[static_cast<size_t>(t)],
            session_.trackSendReverb[static_cast<size_t>(t)],
            (session_.trackPan[static_cast<size_t>(t)] + 1.0) / 2.0,
        };
        for (int slot = 0; slot < 8; ++slot) engine_.setTrackFxParam(slot, tv[slot]);
        engine_.setTrackFxType(t, session_.trackFxType[static_cast<size_t>(t)]);
        // Restore per-track Drop-In FX state.
        int insType = session_.trackInsertType[static_cast<size_t>(t)];
        // Legacy sync: old sessions only persisted trackFxType (0=SAT,1=CRUSH,2=FOLD).
        if (insType == 0 && session_.trackFxType[static_cast<size_t>(t)] > 0)
            insType = session_.trackFxType[static_cast<size_t>(t)];
        engine_.setTrackInsertType(t, insType);
        for (int s = 0; s < 8; ++s)
            engine_.setTrackInsertParam(t, s, session_.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(s)]);
        engine_.setTrackInsertBypass(t, session_.trackInsertBypass[static_cast<size_t>(t)]);
    }
    engine_.setFocusTrack(0);

    engine_.setDelayTempo(session_.delayBpm);
    engine_.setDelayDivision(session_.delayDivision);
    engine_.setDelayPingPong(session_.delayPingPong);
    engine_.setDelayFeedback(session_.delayFeedback);
    engine_.setDelayDamping(session_.delayDamping);
    engine_.setDelayMix(session_.delayMix);
    engine_.setDelayType(session_.delayType);
    engine_.setReverbSize(session_.reverbSize);
    engine_.setReverbDecay(session_.reverbDecay);
    engine_.setReverbDamping(session_.reverbDamping);
    engine_.setReverbMix(session_.reverbMix);
    engine_.setReverbType(session_.reverbType);
    engine_.setMasterThreshold(session_.masterThreshold);
    engine_.setMasterRatio(session_.masterRatio);
    engine_.setMasterAttack(session_.masterAttack);
    engine_.setMasterRelease(session_.masterRelease);
    engine_.setMasterMakeup(session_.masterMakeup);
    engine_.setMasterGain(session_.masterGain);
    engine_.setMasterScSource(session_.masterScSource);
    engine_.setMasterScHpf(session_.masterScHpf);
    engine_.setMasterCompMix(session_.masterCompMix);
    // Seed masterMirror_ so the MASTER tab knobs reflect the loaded session.
    {
        int dlyIdx = 0; double best = 1e9;
        for (int k = 0; k < 12; ++k) {
            double d = std::fabs(kDelayDivisions[k].beats - session_.delayDivision);
            if (d < best) { best = d; dlyIdx = k; }
        }
        const double mv[16] = {
            dlyIdx / 11.0,
            session_.delayFeedback / 0.95,
            session_.delayMix,
            session_.reverbSize,
            session_.reverbMix,
            session_.delayDamping,
            session_.reverbDecay,
            session_.reverbDamping,
            session_.masterScSource / 32.0,
            std::log(std::max(0.5, session_.masterAttack) / 0.5) / std::log(200.0),
            std::log(std::max(15.0, session_.masterRelease) / 15.0) / std::log(80.0),
            session_.masterScHpf / 2000.0,
            session_.masterCompMix,
            (session_.masterThreshold + 40.0) / 40.0,
            (session_.masterRatio - 1.0) / 19.0,
            (session_.masterGain + 24.0) / 48.0,
        };
        for (int slot = 0; slot < 16; ++slot) engine_.setMasterFxParam(slot, mv[slot]);
    }
    engine_.setUsbSend(session_.usbSend);
    engine_.setCcBank(session_.ccBank);
    engine_.setLfoCcLock(session_.lfoCcLock);
    // Restore Strata "USER" wavetable on startup.
    if (!session_.strataUserWav.empty()) {
        auto lib = strata::makeLibraryWithUserFile(session_.strataUserWav);
        for (int c = 0; c < kNumChannels; ++c) {
            Module* m = engine_.module(c);
            auto* sm = dynamic_cast<StrataModule*>(m);
            if (sm) sm->setLibrary(lib);
        }
    }
}

void ExpanderApp::initialise(const juce::String& commandLine) {
    (void)commandLine;
    g_instance = this;

    // Recorder owns no audio hardware; it only drains the engine's ring buffer.
    recorder_ = std::make_unique<SessionRecorder>(engine_);

    // --midi-log: enable verbose MIDI tracing (JUCE exposes argv via getCommandLineParameters).
    const juce::String params = getCommandLineParameters();
    MidiInputRouter::setVerbose(params.contains("--midi-log"));
    engine_.setVerbose(params.contains("--midi-log"));

    registerBuiltinModules();

    const int nPlugins = loadModulePlugins(defaultPluginDir());
    if (nPlugins > 0) {
        std::fprintf(stderr, "[expander] loaded %d user module plugin(s)\n", nPlugins);
    }

    session_ = SessionJson::load(sessionFile());
    applySession();

    // Create the audio backend before the editor (the editor holds a reference).
    AudioConfig cfg;
    cfg.clientName = "expander";
    cfg.overwitchClient = "Digitakt II";
    cfg.connectLocal = true;
    cfg.connectUsb = true;
    cfg.preferJuce = params.contains("--juce-audio");
    cfg.deviceName = session_.audioDevice;  // persisted GUI choice
    for (const auto& p : getCommandLineParameterArray())
        if (p.startsWith("--audio-device=")) cfg.deviceName = p.substring(15).toStdString();
    if (!cfg.preferJuce) {
#if (defined(__unix__) && !defined(__APPLE__))
        audio_ = std::make_unique<JackAudioIO>();
#endif
    }
    if (!audio_) audio_ = std::make_unique<JuceAudioIO>();

    editor_ = std::make_unique<ExpanderEditor>(engine_, session_, midi_, *audio_, midiIn_,
                                               *recorder_);

    // Debug/screenshot flags: --shot-tab=N --shot-page=N --shot-masterpage=N
    //   --shot-channel=N --shot-module=id --shot-exit-ms=N
    bool shotMode = false;
    int shotExitMs = 0;
    juce::String shotFile;
    {
        const juce::StringArray args = juce::JUCEApplicationBase::getCommandLineParameterArray();
        auto intFlag = [&](const char* key, int def) -> int {
            for (const auto& p : args)
                if (p.startsWith(key)) {
                    const juce::String v = p.substring(p.indexOfChar('=') + 1);
                    return v.isEmpty() ? def : v.getIntValue();
                }
            return def;
        };
        auto strFlag = [&](const char* key) -> juce::String {
            for (const auto& p : args)
                if (p.startsWith(key)) return p.substring(p.indexOfChar('=') + 1);
            return juce::String();
        };
        shotMode = args.joinIntoString(" ").contains("--shot-");
        if (shotMode) {
            editor_->debugConfigure(intFlag("--shot-tab", 0), intFlag("--shot-page", 0),
                                    intFlag("--shot-masterpage", 0), intFlag("--shot-channel", 0),
                                    strFlag("--shot-module"));
            shotExitMs = intFlag("--shot-exit-ms", 0);
            shotFile = strFlag("--shot-file");
        }
    }

    // Offscreen render (no window / X server needed): used for headless screenshots.
    if (shotMode && shotFile.isNotEmpty()) {
        for (const auto& p : juce::JUCEApplicationBase::getCommandLineParameterArray()) {
            if (p == "--shot-preset") editor_->debugOpenPresetBrowser();
            if (p == "--shot-io") editor_->debugOpenIoModal();
            if (p == "--shot-help") editor_->debugShowHelp();
            if (p == "--shot-map") editor_->debugOpenMap();
            if (p.startsWith("--shot-mode=")) editor_->debugSetMode(p.substring(11).getIntValue());
            if (p.startsWith("--shot-pdcurve=")) editor_->debugSetParam(1, p.substring(15).getIntValue() / 5.0);
            if (p.startsWith("--shot-amount=")) editor_->debugSetParam(0, p.substring(13).getIntValue() / 127.0);
        }
        juce::Image out(juce::Image::RGB, 960, 720, true);
        juce::Graphics g(out);
        g.fillAll(juce::Colours::black);
        editor_->paint(g);
        // Write an uncompressed PPM (P6); convert to PNG externally if needed.
        juce::FileOutputStream fos{juce::File(shotFile)};
        fos.write("P6\n960 720\n255\n", 15);
        juce::Image::BitmapData bd(out, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < 720; ++y) {
            for (int x = 0; x < 960; ++x) {
                const juce::Colour p = bd.getPixelColour(x, y);
                fos.writeByte(static_cast<char>(p.getRed()));
                fos.writeByte(static_cast<char>(p.getGreen()));
                fos.writeByte(static_cast<char>(p.getBlue()));
            }
        }
        juce::MessageManager::getInstance()->callAsync(
            [] { juce::JUCEApplicationBase::quit(); });
        return;
    }

    mainWindow_ = std::make_unique<ExpanderWindow>(
        "Digispander",
        juce::Colours::black,
        juce::DocumentWindow::closeButton);
    ExpanderEditor* editorRaw = editor_.get();
    mainWindow_->setContentOwned(editor_.release(), true);
    mainWindow_->setResizable(true, true);
    mainWindow_->getConstrainer()->setFixedAspectRatio(
        static_cast<double>(ExpanderEditor::kVW) / ExpanderEditor::kVH);
    mainWindow_->centreWithSize(mainWindow_->getWidth(), mainWindow_->getHeight());
    if (shotMode) mainWindow_->setTopLeftPosition(0, 0);
    mainWindow_->setVisible(true);
    mainWindow_->toFront(true);
    if (shotMode && shotExitMs > 0) {
        std::thread([shotExitMs] {
            std::this_thread::sleep_for(std::chrono::milliseconds(shotExitMs));
            juce::MessageManager::getInstance()->callAsync(
                [] { juce::JUCEApplicationBase::quit(); });
        }).detach();
    }
    juce::MessageManager::callAsync([this] {
        if (mainWindow_ != nullptr && mainWindow_->getContentComponent() != nullptr)
            mainWindow_->getContentComponent()->grabKeyboardFocus();
    });

    if (!audio_->start(engine_, midi_, cfg)) {
        std::fprintf(stderr,
                     "[expander] audio backend not available; running without audio I/O.\n");
    } else {
        session_.profile = audio_->detectedProfile();
        engine_.setProfile(session_.profile);
        std::fprintf(stderr, "[expander] device mode: %s\n", session_.profile.label());
    }

    // Debug: auto-cycle modules to reproduce live-switch crashes.
    {
        const juce::StringArray args = juce::JUCEApplicationBase::getCommandLineParameterArray();
        int switches = 0;
        for (const auto& p : args)
            if (p.startsWith("--shot-switches=")) switches = p.substring(16).getIntValue();
        if (switches > 0) {
            std::thread([editorRaw, switches] {
                std::this_thread::sleep_for(std::chrono::milliseconds(1200));
                for (int i = 0; i < switches; ++i) {
                    juce::MessageManager::getInstance()->callAsync([editorRaw] { editorRaw->debugCycleModule(); });
                    std::this_thread::sleep_for(std::chrono::milliseconds(120));
                }
                juce::MessageManager::getInstance()->callAsync([] { juce::JUCEApplicationBase::quit(); });
            }).detach();
        }
    }

    // MIDI input: honour the persisted selection (empty = AUTO/Digitakt, "ALL", or id).
    if (midiIn_.start(midi_, juce::String(session_.midiDevice))) {
        std::fprintf(stderr, "[expander] MIDI input: %s\n",
                     midiIn_.selectedDeviceName().c_str());
    } else {
        std::fprintf(stderr, "[expander] no MIDI input opened\n");
    }
}

void ExpanderApp::shutdown() {
    // Finalize any in-progress recording before the engine/audio backend go away.
    if (recorder_) recorder_->stop();
    midiIn_.stop();
    if (audio_) audio_->stop();
    // Export every live parameter (mouse + MIDI CC, all tabs) into the session.
    engine_.syncToSession(session_);
    SessionJson::save(session_, sessionFile());
    mainWindow_.reset();
    editor_.reset();
    g_instance = nullptr;
}

void ExpanderApp::systemRequestedQuit() {
    quit();
}

}  // namespace expander