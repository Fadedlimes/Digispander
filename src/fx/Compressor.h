#pragma once

namespace expander {

class Compressor {
public:
    void prepare(double sampleRate);
    void setThreshold(double db);
    void setRatio(double ratio);
    void setAttack(double ms);
    void setRelease(double ms);
    void setMakeup(double db);
    void setMix(double mix);
    void setScHpf(double hz);
    void process(float* L, float* R, int frames);
    // Sidechain variant: `sc` is a mono detector buffer (may be null -> use L/R).
    void processSidechain(float* L, float* R, const float* sc, int frames);
    void reset();
    float gainReduction() const { return gr_; }
    double attack() const { return attack_; }
    double release() const { return release_; }

private:
    double sr_ = 48000.0;
    double threshold_ = -18.0;
    double ratio_ = 4.0;
    double attack_ = 10.0;
    double release_ = 100.0;
    double makeup_ = 0.0;
    double mix_ = 1.0;
    double scHpfHz_ = 0.0;
    double env_ = 0.0;
    double scHpX1_ = 0.0, scHpY1_ = 0.0, scHpR_ = 0.999;
    float gr_ = 0.0f;
};

}  // namespace expander