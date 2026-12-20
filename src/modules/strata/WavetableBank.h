#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace expander {
namespace strata {

struct WavetableBank {
    static constexpr int kFrames = 64;
    static constexpr int kSamples = 256;
    std::string name;
    std::vector<std::array<float, kSamples>> data; // size kFrames
    WavetableBank() : data(kFrames) {}
};

struct WavetableLibrary {
    std::vector<WavetableBank> banks;
};

std::shared_ptr<const WavetableLibrary> makeBuiltinLibrary();
std::shared_ptr<const WavetableLibrary> loadWithUserDir(const std::string& dirPath);
std::shared_ptr<const WavetableLibrary> makeLibraryWithUserFile(const std::string& wavPath);
WavetableBank makeUserBankFromSamples(const std::vector<float>& samples);
bool readWavSamples(const std::string& path, std::vector<float>& samples);

}  // namespace strata
}  // namespace expander
