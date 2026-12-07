#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <memory>

namespace expander {
namespace strata {

struct WavetableBank {
    static constexpr int kFrames = 64;
    static constexpr int kSamples = 256;
    std::string name;
    std::array<std::array<float, kSamples>, kFrames> data{};
};

struct WavetableLibrary {
    std::vector<WavetableBank> banks;
    std::shared_ptr<const WavetableLibrary> next;
};

WavetableLibrary makeBuiltinLibrary();
}  // namespace strata
}  // namespace expander
