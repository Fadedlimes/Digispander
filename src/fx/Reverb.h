#pragma once

#include <array>
#include <vector>

namespace expander {

class Reverb {
public:
    Reverb();
    void prepare(double sampleRate);
    void setSize(double size);
    void setDecay(double decay);
    void setDamping(double damping);
    void setMix(double mix);
    void process(float* L, float* R, int frames);
    void reset();

private:
    struct Comb {
        std::vector<float> buf;
        int pos = 0;
        double store = 0.0;
        double feedback = 0.84;
        double damp = 0.2;
        double damp1 = 0.2;
        double process(double x);
    };
    struct Allpass {
        std::vector<float> buf;
        int pos = 0;
        double feedback = 0.5;
        double process(double x);
    };

    double sr_ = 48000.0;
    double size_ = 0.75;
    double decay_ = 0.75;
    double damping_ = 0.4;
    double mix_ = 0.25;
    std::array<Comb, 4> combL_, combR_;
    std::array<Allpass, 2> apL_, apR_;
};

}  // namespace expander