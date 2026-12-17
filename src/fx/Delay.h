#pragma once

#include <vector>

namespace expander {

class Delay {
public:
    enum class Type { Clean = 0, Tape = 1, Bbd = 2 };

    Delay();
    void prepare(double sampleRate, int maxBlock);
    void setTempo(double bpm);
    void setDivision(double division);  // 1.0 = 1/4, 0.5 = 1/8, 0.25 = 1/16 ...
    void setFeedback(double f);
    void setDamping(double d);
    void setMix(double m);
    void setPingPong(bool p);
    void setType(int type);  // clamped 0..2 (Clean/Tape/BBD); no allocation
    int type() const { return type_; }
    void setWetOnly(bool wetOnly);  // when true, output PURE wet (send-return mode)
    bool wetOnly() const { return wetOnly_; }
    void process(float* L, float* R, int frames);
    void reset();

private:
    double sr_ = 48000.0;
    double bpm_ = 120.0;
    double division_ = 0.5;
    double feedback_ = 0.35;
    double damping_ = 0.4;
    double mix_ = 0.3;
    bool pingPong_ = true;
    int type_ = 0;
    bool wetOnly_ = false;  // send-return mode: output PURE wet (no dry passthrough)
    std::vector<float> bufL_, bufR_;
    int write_ = 0;
    double delaySmooth_ = 0.0;
    bool delayInit_ = false;
    double dampL_ = 0.0, dampR_ = 0.0;
    // Tape (1) loop colouring + wow/flutter phases.
    double tapeHpL_ = 0.0, tapeHpR_ = 0.0;    // ~75 Hz high-pass states
    double tapeLpL_ = 0.0, tapeLpR_ = 0.0;    // extra darkening low-pass states
    double wowPhase_ = 0.0;                   // 0.55 Hz
    double flutterPhase_ = 0.0;               // 5.2 Hz
    // BBD (2) second cascaded low-pass pole (steeper rolloff than Clean).
    double bbdLp2L_ = 0.0, bbdLp2R_ = 0.0;
};

}  // namespace expander
