#include "ParameterMap.h"

#include <algorithm>
#include <cmath>

namespace expander {

int ccBase(int bank) { return (bank == 0) ? 16 : 70; }
int ccForSlot(int bank, int slot) { return ccBase(bank) + slot; }

int choiceCount(const std::string& name) {
    if (name == "Mode") return 4;     // 606/707/808/909
    if (name == "Voice") return 6;    // KICK/SNARE/HAT/RIDE/TOM/CRASH
    if (name == "WAVE" || name == "Wave" || name == "Waveform") return 3;
    if (name == "VOICES") return 4;   // 1/3/5/7 labels
    if (name == "CURVE") return 6;    // saw/square/pulse/double-sine/half-sine/resonant
    if (name == "Ops") return 2;      // 3OP/4OP
    if (name == "RATIO") return 10;   // quantized ratios
    if (name == "ALGO") return 8;     // 4x3OP + 4x4OP
    if (name == "SRC") return 18;     // INT + TRK1..16 + EXT
    if (name == "FREEZE") return 3;   // LIVE/THRU/FRZ
    return 4;
}

int ratioIndex(double norm) {
    return std::clamp(static_cast<int>(std::round(norm * 9.0)), 0, 9);
}

double ratioValue(int index) {
    static const double kRatios[10] = {0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0};
    return kRatios[std::clamp(index, 0, 9)];
}

int choiceQuantize(const std::string& name, double norm) {
    return choiceIndex(choiceCount(name), norm);
}

bool isLogParam(const ParamSpec& p) {
    return p.min > 0.0 && (p.max / p.min) >= 10.0 &&
           (p.hint == WidgetHint::Filter || p.hint == WidgetHint::Envelope);
}

double normToValue(const ParamSpec& p, double norm) {
    norm = std::clamp(norm, 0.0, 1.0);
    if (isLogParam(p)) return p.min * std::pow(p.max / p.min, norm);
    return p.min + (p.max - p.min) * norm;
}

double valueToNorm(const ParamSpec& p, double value) {
    if (p.max == p.min) return 0.0;
    if (isLogParam(p))
        return std::clamp(std::log(std::max(value, p.min) / p.min) / std::log(p.max / p.min), 0.0, 1.0);
    return std::clamp((value - p.min) / (p.max - p.min), 0.0, 1.0);
}

int ccToParamIndex(const Module* m, int cc, int bank) {
    if (m == nullptr) return -1;
    const int base = ccBase(bank);
    const int slot = cc - base;
    if (slot < 0 || slot >= 16) return -1;
    // The module's ParamSpec.cc is authored relative to bank 0 (16..31); slot maps directly.
    return (slot < m->numParams()) ? slot : -1;
}

}  // namespace expander