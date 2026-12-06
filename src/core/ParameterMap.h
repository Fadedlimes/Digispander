#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "Module.h"

namespace expander {

int ccBase(int bank);
int ccForSlot(int bank, int slot);

// Shared Choice quantization: maps a normalized 0..1 to a discrete index so the
// UI label and the DSP setParam can never disagree. Name selects the option set.
int choiceQuantize(const std::string& name, double norm);
int choiceCount(const std::string& name);

// Shared equal-width bin quantization used by BOTH the editor readout and DSP.
inline int choiceIndex(int numChoices, double norm) {
    if (numChoices <= 1) return 0;
    const double n = std::clamp(norm, 0.0, 0.999999);
    return std::clamp(static_cast<int>(std::floor(n * numChoices)), 0, numChoices - 1);
}

// Quantized musical ratio table (index 0..9): 0.5,1,1.5,2,3,4,5,6,7,8.
int ratioIndex(double norm);
double ratioValue(int index);

double normToValue(const ParamSpec& p, double norm);
double valueToNorm(const ParamSpec& p, double value);
bool isLogParam(const ParamSpec& p);
// Find param index by actual CC, honouring the bank base.
int ccToParamIndex(const Module* m, int cc, int bank);

}  // namespace expander