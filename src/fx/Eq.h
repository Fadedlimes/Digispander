#pragma once

#include "Biquad.h"

namespace expander {

class Eq {
public:
    void prepare(double sampleRate);
    void setLow(double gainDb);
    void setMid(double gainDb);
    void setHigh(double gainDb);
    void process(float* L, float* R, int frames);
    void reset();  // zero biquad states (coeffs/gains preserved)

private:
    double sr_ = 48000.0;
    Biquad lowL_, lowR_, midL_, midR_, highL_, highR_;
    double low_ = 0.0, mid_ = 0.0, high_ = 0.0;
};

}  // namespace expander