#include "Drive.h"

#include <cmath>

namespace expander {

void Drive::setAmount(double amount) {
    amount_ = amount;
}

void Drive::process(float* L, float* R, int frames) {
    if (amount_ <= 0.0) {
        return;
    }
    const double drive = 1.0 + amount_ * 8.0;
    const double norm = 1.0 / std::tanh(drive);
    for (int i = 0; i < frames; ++i) {
        L[i] = static_cast<float>(std::tanh(L[i] * drive) * norm);
        R[i] = static_cast<float>(std::tanh(R[i] * drive) * norm);
    }
}

}  // namespace expander