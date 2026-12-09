#pragma once
#include <array>
#include <cmath>
#include "Module.h"

namespace expander {

class StratimModule : public Module {
public:
    StratimModule();
    ~StratimModule() = default;

    const char* id() const override { return "stratim"; }
    int numParams() const override { return 16; }
    const ParamSpec* params() const override { return specs_.data(); }
    int numConfigParams() const override { return 8; }
    const ParamSpec* configParams() const override { return cfgSpecs_.data(); }

    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void setConfigParam(int index, double norm) override;
    void reset() override;
    bool supportsArp() const override { return true; }

    void process(const MidiEvent* evts, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;

private:
    static constexpr double kPi = 3.14159265358979323846;

    std::array<ParamSpec, 16> specs_{};
    std::array<ParamSpec, 8> cfgSpecs_{};
    std::array<double, 16> norm_{};
    std::array<double, 8> cnorm_{};

    double sr_ = 48000.0;

    struct Held { int note = -1; float vel = 0.0f; bool active = false; };
    std::array<Held, 16> held_{};
    int heldCount_ = 0;

    int currentNote_ = -1;
    float currentVel_ = 0.0f;
    bool gate_ = false;
    bool sounding_ = false;

    double pitch_ = 60.0;
    double targetPitch_ = 60.0;
    double pitchBend_ = 0.0;

    // glide
    int glideMode_ = 0; // 0 exp,1 lin-time,2 lin-rat
    double glideStart_ = 60.0;
    double glideTarget_ = 60.0;
    double glideTau_ = 0.0;
    int glideTotal_ = 0;
    int glideRem_ = 0;

    // envelopes
    double fEnv_ = 0.0;
    double aEnv_ = 0.0;
    int fStage_ = 0; // 0 idle,1 attack,2 decay,3 sustain,4 release
    int aStage_ = 0;
    double fAtk_ = 0.001, fDec_ = 0.35, fSus_ = 0.15, fRel_ = 0.25;
    double aAtk_ = 0.002, aDec_ = 0.45, aSus_ = 0.85, aRel_ = 0.18;

    // smoothing
    double smCutoff_ = 1400.0;
    double smReso_ = 0.2;
    double smSemi_ = 0.0;
    double smBeat_ = 0.3;
    double smV1_ = 0.75;
    double smV2_ = 0.70;
    double smEnvMod_ = 0.45;
    double smVol_ = 0.707; // -3dB
    double smFc_ = 1400.0;

    // filter state
    double s1_ = 0, s2_ = 0, s3_ = 0, s4_ = 0;

    // vco phases
    double ph1_ = 0.0;
    double ph2_ = 0.0;

    // helpers
    void triggerEnvelopes(bool resetToZero, bool doTrigger);
    void setupGlide(bool legatoTransition, bool wasSounding);
    int winnerNote() const;
    void addHeld(int note, float vel);
    void removeHeld(int note);
};

}  // namespace expander
