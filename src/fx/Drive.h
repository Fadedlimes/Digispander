#pragma once

namespace expander {

class Drive {
public:
    void setAmount(double amount);
    void process(float* L, float* R, int frames);

private:
    double amount_ = 0.0;
};

}  // namespace expander