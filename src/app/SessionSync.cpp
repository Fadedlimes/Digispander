#include "SessionSync.h"

#include <cmath>

#include "ModuleRegistry.h"
#include "ParameterMap.h"
#include "TrackInsert.h"
#include "StrataModule.h"
#include "WavetableBank.h"

namespace expander {

void applySessionToEngine(AudioEngine& engine, const Session& session) {
    for (int c = 0; c < kNumChannels; ++c) {
        const std::string& want = session.channelModule[static_cast<size_t>(c)];
        Module* cur = engine.module(c);
        if (cur == nullptr || want != cur->id()) {
            auto mod = createModule(want);
            if (mod != nullptr) {
                engine.setModule(c, std::move(mod));
            }
        }
        for (int i = 0; i < 16; ++i) {
            engine.setChannelParam(c, i,
                                    session.channelParam[static_cast<size_t>(c)]
                                        [static_cast<size_t>(i)]);
        }
        for (int i = 0; i < 8; ++i) {
            engine.setChannelArpParam(c, i,
                                       session.channelArp[static_cast<size_t>(c)]
                                           [static_cast<size_t>(i)]);
        }
        for (int i = 0; i < 24; ++i) {
            engine.setChannelLfoParam(c, i,
                                    session.channelLfo[static_cast<size_t>(c)]
                                        [static_cast<size_t>(i)]);
        }
        for (int i = 0; i < 8; ++i) {
            engine.setChannelConfigParam(c, i,
                                         session.channelConfigParam[static_cast<size_t>(c)]
                                             [static_cast<size_t>(i)]);
            engine.setConfigMirror(c, i, static_cast<float>(session.channelConfigParam[static_cast<size_t>(c)][static_cast<size_t>(i)]));
        }
        for (int i = 0; i < 16; ++i) {
            const int cc = session.customCcMap[static_cast<size_t>(c)][static_cast<size_t>(i)];
            engine.setSlotCc(c, i, cc);
        }
        engine.setChannelGain(c, session.channelGain[static_cast<size_t>(c)]);
        engine.setChannelPan(c, session.channelPan[static_cast<size_t>(c)]);
        engine.setChannelSendDelay(c, session.channelSendDelay[static_cast<size_t>(c)]);
        engine.setChannelSendReverb(c, session.channelSendReverb[static_cast<size_t>(c)]);
        engine.setTrackPattern(c, session.channelPatterns[static_cast<size_t>(c)]);
        engine.setTrackUserMute(c, session.trackUserMute[static_cast<size_t>(c)]);
        engine.setTrackUserSolo(c, session.trackUserSolo[static_cast<size_t>(c)]);
    }

    for (int t = 0; t < kNumTracks; ++t) {
        engine.setFocusTrack(t);
        const double tv[8] = {
            session.trackGain[static_cast<size_t>(t)] / 2.0,
            (session.trackLow[static_cast<size_t>(t)] + 24.0) / 48.0,
            (session.trackMid[static_cast<size_t>(t)] + 24.0) / 48.0,
            (session.trackHigh[static_cast<size_t>(t)] + 24.0) / 48.0,
            session.trackDrive[static_cast<size_t>(t)],
            session.trackSendDelay[static_cast<size_t>(t)],
            session.trackSendReverb[static_cast<size_t>(t)],
            (session.trackPan[static_cast<size_t>(t)] + 1.0) / 2.0,
        };
        for (int slot = 0; slot < 8; ++slot) engine.setTrackFxParam(slot, tv[slot]);
        engine.setTrackFxType(t, session.trackFxType[static_cast<size_t>(t)]);
        int insType = session.trackInsertType[static_cast<size_t>(t)];
        if (insType == 0 && session.trackFxType[static_cast<size_t>(t)] > 0)
            insType = session.trackFxType[static_cast<size_t>(t)];
        engine.setTrackInsertType(t, insType);
        for (int s = 0; s < 8; ++s)
            engine.setTrackInsertParam(t, s, session.trackInsertParam[static_cast<size_t>(t)][static_cast<size_t>(s)]);
        engine.setTrackInsertBypass(t, session.trackInsertBypass[static_cast<size_t>(t)]);
    }
    engine.setFocusTrack(0);

    engine.setDelayTempo(session.delayBpm);
    engine.setDelayDivision(session.delayDivision);
    engine.setDelayPingPong(session.delayPingPong);
    engine.setDelayFeedback(session.delayFeedback);
    engine.setDelayDamping(session.delayDamping);
    engine.setDelayMix(session.delayMix);
    engine.setDelayType(session.delayType);
    engine.setReverbSize(session.reverbSize);
    engine.setReverbDecay(session.reverbDecay);
    engine.setReverbDamping(session.reverbDamping);
    engine.setReverbMix(session.reverbMix);
    engine.setReverbType(session.reverbType);
    engine.setMasterThreshold(session.masterThreshold);
    engine.setMasterRatio(session.masterRatio);
    engine.setMasterAttack(session.masterAttack);
    engine.setMasterRelease(session.masterRelease);
    engine.setMasterMakeup(session.masterMakeup);
    engine.setMasterGain(session.masterGain);
    engine.setMasterScSource(session.masterScSource);
    engine.setMasterScHpf(session.masterScHpf);
    engine.setMasterCompMix(session.masterCompMix);
    {
        int dlyIdx = 0; double best = 1e9;
        for (int k = 0; k < 12; ++k) {
            double d = std::fabs(kDelayDivisions[k].beats - session.delayDivision);
            if (d < best) { best = d; dlyIdx = k; }
        }
        const double mv[16] = {
            dlyIdx / 11.0,
            session.delayFeedback / 0.95,
            session.delayMix,
            session.reverbSize,
            session.reverbMix,
            session.delayDamping,
            session.reverbDecay,
            session.reverbDamping,
            session.masterScSource / 32.0,
            std::log(std::max(0.5, session.masterAttack) / 0.5) / std::log(200.0),
            std::log(std::max(15.0, session.masterRelease) / 15.0) / std::log(80.0),
            session.masterScHpf / 2000.0,
            session.masterCompMix,
            (session.masterThreshold + 40.0) / 40.0,
            (session.masterRatio - 1.0) / 19.0,
            (session.masterGain + 24.0) / 48.0,
        };
        for (int slot = 0; slot < 16; ++slot) engine.setMasterFxParam(slot, mv[slot]);
    }
    engine.setUsbSend(session.usbSend);
    engine.setCcBank(session.ccBank);
    engine.setLfoCcLock(session.lfoCcLock);
    if (!session.strataUserWav.empty()) {
        auto lib = strata::makeLibraryWithUserFile(session.strataUserWav);
        for (int c = 0; c < kNumChannels; ++c) {
            Module* m = engine.module(c);
            auto* sm = dynamic_cast<StrataModule*>(m);
            if (sm) sm->setLibrary(lib);
        }
    } else {
        auto lib = strata::makeBuiltinLibrary();
        for (int c = 0; c < kNumChannels; ++c) {
            Module* m = engine.module(c);
            auto* sm = dynamic_cast<StrataModule*>(m);
            if (sm) sm->setLibrary(lib);
        }
    }
}

}  // namespace expander
