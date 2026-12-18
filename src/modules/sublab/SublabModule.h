#pragma once
// SUBLAB: pure-C++ real-time-safe split-band phase-locked sub-bass engine
// (Module #16). No JUCE, no heap, no locks.
//   Sub band (<~100 Hz): 100% mono, phase-locked sine at 1x fundamental
//   (Digitakt MIDI pitch 1:1), plus a gentle <=25% -1 oct sub-harmonic rolled
//   off smoothly below 28 Hz sub-octave frequency (no infrasonic mud on low
//   notes). Blended by SUB LVL.
//   Upper band: morphable core wave (Sine->Tri->Rounded Bass Saw->Hollow
//   Pulse) through West-Coast wavefolder (FOLD) and asymmetric tube/tanh
//   saturation (DRIVE), then DC-blocked and high-passed so grit never muddies
//   or phase-cancels the clean 1x sub fundamental. Resonant LPF
//   (CUTOFF/RESO) with sub-gain compensation.
//   Pitch-drop punch envelope (PUNCH/PUNCH T) for 808/club snap.
//   Mono-legato with GLIDE (phase continuity on slides, reset on fresh hit).
//   Stereo WIDTH applied strictly above ~250 Hz via Niemitalo 90 deg
//   quadrature allpass decorrelation (no L/R bias; L+R mono sum retains energy).
#include <array>
#include <cstdint>

#include "Biquad.h"
#include "Module.h"

namespace expander {

class SublabModule : public Module {
public:
    SublabModule();

    const char* id() const override { return "sublab"; }
    int numParams() const override { return 16; }
    int numConfigParams() const override { return 0; }
    const ParamSpec* params() const override { return specs_.data(); }

    void prepare(double sampleRate, int maxBlock) override;
    void setParam(int index, double norm) override;
    void process(const MidiEvent* events, int n, const float* inL, const float* inR,
                 float* L, float* R, int frames) override;
    void reset() override;
    bool supportsArp() const override { return true; }

private:
    static constexpr double kSubMinHz = 28.0;        // sub-octave rolloff floor (Hz)
    static constexpr double kSubOctFullHz = 56.0;    // sub-octave full mix (Hz)
    static constexpr double kUpperHpfHz = 85.0;       // upper band HPF (separates from sub)
    static constexpr double kWidthCrossoverHz = 250.0; // width band floor (well above sub)

    struct Voice {
        int note = -1;
        int targetNote = -1;
        double pitch = 0.0;      // current smoothed pitch (Hz)
        double targetPitch = 0.0;
        double phase = 0.0;      // 1x fundamental phase [0,1)
        double subOctPhase = 0.0; // -1 oct sub-harmonic phase [0,1)
        double env = 0.0;        // ADSR 0..1
        int envStage = 0;        // 0 idle,1 atk,2 dec,3 sus,4 rel
        double punchEnv = 0.0;   // pitch-drop transient 1..0
        double vel = 0.0;
        double velGain = 1.0;    // voice amplitude scaled from velocity
        bool active = false;
    };

    // per-sample smoothed parameter cache
    struct Params {
        double subLvl = 0.75;
        double shape = 0.25;
        double fold = 0.20;
        double drive = 0.25;
        double punchSemi = 7.0;
        double punchTms = 18.0;
        double glideMs = 0.0;
        double octave = 0.0;
        double atkMs = 2.5;
        double decMs = 320.0;
        double susPct = 80.0;
        double relMs = 65.0;
        double cutoffHz = 2400.0;
        double reso = 1.2;
        double width = 0.25;
        double volDB = -3.0;
    };

    // one-pole DC blocker (RT-safe, no heap)
    struct DcBlocker {
        double x1 = 0.0, y1 = 0.0;
        double process(double x) {
            const double y = x - x1 + 0.995 * y1;
            x1 = x;
            y1 = y;
            return y;
        }
        void reset() { x1 = 0.0; y1 = 0.0; }
    };

    // morphable core oscillator: Sine -> Tri -> Rounded Bass Saw -> Hollow Pulse
    static double coreWave(double p, double shape);

    // bounded West-Coast wavefolder (3 reflection passes max)
    static double wavefold(double x, double fold);

    // asymmetric tube/tanh saturation
    static double tubeDrive(double x, double drive);

    // note -> Hz with OCTAVE transpose
    double noteHz(int note, double octave);

    void startNote(int note, double vel, bool legato);
    void releaseNote();
    void glidePitch();
    void advancePhase();
    void envTick();
    double renderSub();
    void renderUpper(double sub, double& outL, double& outR);

    std::array<ParamSpec, 16> specs_;
    std::array<double, 16> norm_ = {};
    Params p_;
    Voice v_;

    // Held-note tracker for mono-legato (zero-heap, fixed size).
    std::array<int, 16> heldNotes_{};
    int heldCount_ = 0;

    double sr_ = 48000.0;
    double invSr_ = 1.0 / 48000.0;

    // filters (fixed-size members, no heap)
    Biquad lpfL_, lpfR_;           // resonant lowpass on upper band
    Biquad hpfUpper1_, hpfUpper2_; // mono 4th-order HPF (~130 Hz) separating upper from sub
    Biquad lpfWidth1_, lpfWidth2_; // LR4 250 Hz lowpass pair on mono total
    Biquad hpfWidth1_, hpfWidth2_; // LR4 250 Hz highpass pair on mono total
    DcBlocker dcL_, dcR_;

    // Niemitalo 90 deg quadrature allpass pair (z^-2 sections, a = coeff^2)
    struct HilbertAllpass {
        double a = 0.0;
        double x1 = 0.0, x2 = 0.0;
        double y1 = 0.0, y2 = 0.0;
        double process(double x) {
            const double y = a * (x + y2) - x2;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
        void reset() { x1 = x2 = y1 = y2 = 0.0; }
    };
    // 4-stage Niemitalo z^-2 allpass chain (single process call)
    struct HilbertChain4 {
        HilbertAllpass s[4];
        double process(double x) {
            double y = x;
            for (int i = 0; i < 4; ++i) y = s[i].process(y);
            return y;
        }
        void reset() { for (int i = 0; i < 4; ++i) s[i].reset(); }
    };
    HilbertChain4 apWidthLow_;   // 4-stage a_m Hilbert chain on low
    HilbertChain4 apWidthM_;     // 4-stage a_m Hilbert chain on high
    HilbertChain4 apWidthS_;     // 4-stage a_s Hilbert chain on high
    double sHiDelay_ = 0.0;      // 1-sample input delay on sHi path

    double lastFiniteL_ = 0.0, lastFiniteR_ = 0.0;
};

}  // namespace expander
