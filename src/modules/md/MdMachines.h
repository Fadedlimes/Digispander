#pragma once
// Immutable metadata + unified dispatcher for the vendored OP-XY-MNMD
// Machinedrum voices (third_party/opxy_mnmd). Pure C++17, no JUCE, no heap.
// Phase 2A: does not touch ModuleRegistry/SessionJson.
#include <opxy/audio.hpp>

#include "md_dsp.hpp"

namespace expander {
namespace md {

enum class MdFamily { THUMP = 0, ALLOY = 1 };

struct MdMachineInfo {
    const char* label;        // e.g. "TRX-BD"
    int slotCount;            // 1..8 non-empty slots
    const char* const* slots; // 8 labels (uppercase, <=6 chars), "" = empty
    const int* defaults;      // 8 default values, 0..127 (empty slots 0)
    float level;              // catalog.LEVELS calibration (1.0 = unity)
};

int mdFamilyCount(MdFamily family);
const MdMachineInfo& mdMachineInfo(MdFamily family, int index);

// Fixed, aligned storage for the largest voice State (pi_cymbal = 420 bytes).
struct MdState {
    alignas(8) unsigned char bytes[512];
};

// reset() only on init / machine switch; trigger() per note-on (modal tails and
// choke state in Common survive between notes).
void mdReset(MdFamily family, int index, MdState& state, ::md::Common& common, unsigned owner);
void mdTrigger(MdFamily family, int index, MdState& state, ::md::Common& common);
void mdRender(MdFamily family, int index, MdState& state, ::md::Common& common,
              opxy::Output out, const opxy::i32* params, opxy::Pitch pitch);

}  // namespace md
}  // namespace expander