#include "Eq.h"

namespace expander {

void Eq::prepare(double sampleRate) {
    sr_ = sampleRate;
    lowL_.setLowShelf(sr_, 200.0, low_, 0.707);
    lowR_.setLowShelf(sr_, 200.0, low_, 0.707);
    midL_.setPeaking(sr_, 1000.0, mid_, 1.0);
    midR_.setPeaking(sr_, 1000.0, mid_, 1.0);
    highL_.setHighShelf(sr_, 4000.0, high_, 0.707);
    highR_.setHighShelf(sr_, 4000.0, high_, 0.707);
    lowL_.reset(); lowR_.reset();
    midL_.reset(); midR_.reset();
    highL_.reset(); highR_.reset();
}

void Eq::reset() {
    lowL_.reset(); lowR_.reset();
    midL_.reset(); midR_.reset();
    highL_.reset(); highR_.reset();
}

void Eq::setLow(double gainDb) {
    if (gainDb == low_) return;
    low_ = gainDb;
    lowL_.setLowShelf(sr_, 200.0, low_, 0.707);
    lowR_.setLowShelf(sr_, 200.0, low_, 0.707);
}

void Eq::setMid(double gainDb) {
    if (gainDb == mid_) return;
    mid_ = gainDb;
    midL_.setPeaking(sr_, 1000.0, mid_, 1.0);
    midR_.setPeaking(sr_, 1000.0, mid_, 1.0);
}

void Eq::setHigh(double gainDb) {
    if (gainDb == high_) return;
    high_ = gainDb;
    highL_.setHighShelf(sr_, 4000.0, high_, 0.707);
    highR_.setHighShelf(sr_, 4000.0, high_, 0.707);
}

void Eq::process(float* L, float* R, int frames) {
    for (int i = 0; i < frames; ++i) {
        const double l = lowL_.process(L[i]);
        const double m = midL_.process(l);
        L[i] = static_cast<float>(highL_.process(m));
        const double r = lowR_.process(R[i]);
        const double mr = midR_.process(r);
        R[i] = static_cast<float>(highR_.process(mr));
    }
}

}  // namespace expander