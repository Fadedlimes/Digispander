#pragma once
#include <opxy/audio.hpp>

#include "md_dsp.hpp"

namespace expander {
namespace mnm {

struct MnmMachineInfo {
    const char* label;
    int slotCount;
    const char* const* slots;
    const int* defaults;
    float level;
};

int mnmMachineCount();
const MnmMachineInfo& mnmMachineInfo(int index);

struct MnmState {
    alignas(8) unsigned char bytes[512];
};

void mnmReset(int index, MnmState& state, ::md::Common& common, unsigned owner);
void mnmTrigger(int index, MnmState& state, ::md::Common& common);
void mnmRender(int index, MnmState& state, ::md::Common& common,
               opxy::Output out, const opxy::i32* params, opxy::Pitch pitch);

}  // namespace mnm
}  // namespace expander
