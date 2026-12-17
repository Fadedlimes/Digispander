#pragma once

#include <array>
#include <vector>

namespace expander {

class Reverb {
public:
    enum class Type { Hall = 0, Spring = 1, Plate = 2 };

    Reverb();
    void prepare(double sampleRate);
    void setType(int type);  // clamped 0..2; clears all filter states on change
    int type() const { return type_; }
    void setSize(double size);
    void setDecay(double decay);
    void setDamping(double damping);
    void setMix(double mix);
    void process(float* L, float* R, int frames);
    void reset();
    void setWetOnly(bool wetOnly);  // when true, output PURE wet (send-return mode)
    bool wetOnly() const { return wetOnly_; }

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

    void clearAllStates();
    void processHall(float* L, float* R, int frames);
    void processSpring(float* L, float* R, int frames);
    void processPlate(float* L, float* R, int frames);

    double sr_ = 48000.0;
    int type_ = 0;
    double size_ = 0.75;
    double decay_ = 0.75;
    double damping_ = 0.4;
    double mix_ = 0.25;
    bool wetOnly_ = false;  // send-return mode: output PURE wet (no dry passthrough)

    // Hall (0): existing Freeverb-style 4 comb + 2 allpass per side.
    std::array<Comb, 4> combL_, combR_;
    std::array<Allpass, 2> apL_, apR_;

    // Spring (1): mono dispersive all-pass cascade -> dual feedback tanks.
    // All buffers pre-allocated in prepare() at max (size=1) tank length.
    std::array<Allpass, 7> springAp_{};
    std::vector<float> springTankL_, springTankR_;
    int springWrite_ = 0;
    double springHpState_ = 0.0;   // ~180 Hz input high-pass state
    double springLpState_ = 0.0;   // ~5500 Hz input low-pass state (damping-scaled)
    double springTankLpL_ = 0.0;   // tank feedback damping filters
    double springTankLpR_ = 0.0;
    double springPhase_ = 0.0;     // tank length modulation phase

    // Plate (2): 4 input diffusers -> cross-coupled figure-8 tank.
    // All buffers pre-allocated in prepare() at max (size=1) tank length.
    std::array<Allpass, 4> plateDiff_{};
    std::array<Allpass, 2> plateApL_{};
    std::array<Allpass, 2> plateApR_{};
    std::vector<float> plateTankL_, plateTankR_;
    int plateWrite_ = 0;
    double plateLpL_ = 0.0;        // cross-coupled feedback damping filters
    double plateLpR_ = 0.0;
    double platePhase_ = 0.0;      // tank length modulation phase
};

}  // namespace expander
