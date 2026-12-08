#pragma once

#include <vector>

namespace expander {

class Delay {
public:
    Delay();
    void prepare(double sampleRate, int maxBlock);
    void setTempo(double bpm);
    void setDivision(double division);  // 1.0 = 1/4, 0.5 = 1/8, 0.25 = 1/16 ...
    void setFeedback(double f);
    void setDamping(double d);
    void setMix(double m);
    void setPingPong(bool p);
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
    std::vector<float> bufL_, bufR_;
    int write_ = 0;
    double delaySmooth_ = 0.0;
    bool delayInit_ = false;
    double dampL_ = 0.0, dampR_ = 0.0;
};

}  // namespace expander