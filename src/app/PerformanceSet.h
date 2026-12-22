#pragma once

#include <array>
#include <string>
#include <vector>

namespace expander {

enum class PerfQuantize { Instant = 0, Beat1 = 1, Bar1 = 2, Bar2 = 3, Bar4 = 4 };
enum class PerfFollowAction { Hold = 0, Next = 1, Wrap = 2 };

struct PerfSlot {
    std::string projectName;
    PerfFollowAction follow = PerfFollowAction::Hold;
    int lengthBars = 4;
};

struct PerformanceSet {
    std::string name = "DEFAULT";
    PerfQuantize quantize = PerfQuantize::Bar1;
    bool midiProgramChange = false;
    std::array<PerfSlot, 16> slots{};
};

class PerformanceSetStore {
public:
    static std::string rootDir();
    static std::vector<std::string> list(const std::string& customDir = "");
    static bool save(const PerformanceSet& set, const std::string& customDir = "");
    static bool load(const std::string& name, PerformanceSet& out, const std::string& customDir = "");
    static bool remove(const std::string& name, const std::string& customDir = "");
};

}  // namespace expander
