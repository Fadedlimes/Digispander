#include "MnmMachines.h"

#include "sid_6581.hpp"
#include "swave.hpp"
#include "fmp.hpp"
#include "vo_6.hpp"

namespace expander {
namespace mnm {

static const char* kSidSlots[8] = {"PW","PWAD","PWRS","WAVE","MOD","MSRC","MFRQ",""};
static const int kSidDefaults[8] = {32,0,0,38,0,0,64,64};
static const char* kSawSlots[8] = {"UNIL","UNIW","UNIX","","SUBX","SUB1","SUB2",""};
static const int kSawDefaults[8] = {40,30,0,0,0,30,0,64};
static const char* kPulseSlots[8] = {"UNIL","UNIW","SUB1","SUB2","PW","PWAD","PWRS",""};
static const int kPulseDefaults[8] = {30,20,30,0,64,20,0,64};
static const char* kEnsSlots[8] = {"PCH2","PCH3","PCH4","WAVE","PW","CHRL","CHRW",""};
static const int kEnsDefaults[8] = {84,99,62,0,64,40,40,64};
static const char* kStatSlots[8] = {"FRQ1","FIN1","ENV1","FB1","FRQ2","VOL2","TONE",""};
static const int kStatDefaults[8] = {82,64,92,0,114,24,80,64};
static const char* kParSlots[8] = {"FRQ1","ENV1","FRQ2","ENV2","FRQ3","ENV3","TONE",""};
static const int kParDefaults[8] = {82,48,104,90,114,104,72,64};
static const char* kDynSlots[8] = {"FRQ1","FEN1","VOL1","VEN1","FRQ2","ENV2","FB2",""};
static const int kDynDefaults[8] = {64,64,40,92,64,88,0,64};
static const char* kVo6Slots[8] = {"VOC1","VOC2","VSW","VOIC","CONS","CLEN","CVOL",""};
static const int kVo6Defaults[8] = {120,58,127,0,0,30,80,64};

static const char* const* kSlotTables[8] = {
    kSidSlots,kSawSlots,kPulseSlots,kEnsSlots,kStatSlots,kParSlots,kDynSlots,kVo6Slots
};
static const int* kDefaultTables[8] = {
    kSidDefaults,kSawDefaults,kPulseDefaults,kEnsDefaults,kStatDefaults,kParDefaults,kDynDefaults,kVo6Defaults
};

static const char* kLabels[8] = {
    "SID-6581","SW-SAW","SW-PLS","SW-ENS","FM-STAT","FM-PAR","FM-DYN","VO-6"
};

int mnmMachineCount() { return 8; }

const MnmMachineInfo& mnmMachineInfo(int index) {
    static MnmMachineInfo infos[8];
    static bool init = false;
    if (!init) {
        for (int i=0;i<8;++i) {
            infos[i].label = kLabels[i];
            infos[i].slotCount = 7; // 7 active (TUNE fixed)
            infos[i].slots = kSlotTables[i];
            infos[i].defaults = kDefaultTables[i];
            infos[i].level = 1.0f;
        }
        init = true;
    }
    if (index < 0 || index >= 8) index = 0;
    return infos[index];
}

void mnmReset(int index, MnmState& state, ::md::Common& common, unsigned owner) {
    // zero state
    for (int i=0;i<512;++i) state.bytes[i]=0;
    ::md::sid_6581::State* sp = nullptr;
    switch (index) {
        case 0: ::md::sid_6581::reset(*reinterpret_cast<::md::sid_6581::State*>(state.bytes), common, owner); break;
        case 1: ::md::swave_saw::reset(*reinterpret_cast<::md::swave_saw::State*>(state.bytes), common, owner); break;
        case 2: ::md::swave_pulse::reset(*reinterpret_cast<::md::swave_pulse::State*>(state.bytes), common, owner); break;
        case 3: ::md::swave_ens::reset(*reinterpret_cast<::md::swave_ens::State*>(state.bytes), common, owner); break;
        case 4: ::md::fmpstat::reset(*reinterpret_cast<::md::fmpstat::State*>(state.bytes), common, owner); break;
        case 5: ::md::fmppar::reset(*reinterpret_cast<::md::fmppar::State*>(state.bytes), common, owner); break;
        case 6: ::md::fmpdyn::reset(*reinterpret_cast<::md::fmpdyn::State*>(state.bytes), common, owner); break;
        case 7: ::md::vo_6::reset(*reinterpret_cast<::md::vo_6::State*>(state.bytes), common, owner); break;
        default: break;
    }
}

void mnmTrigger(int index, MnmState& state, ::md::Common& common) {
    switch (index) {
        case 0: ::md::sid_6581::trigger(*reinterpret_cast<::md::sid_6581::State*>(state.bytes), common); break;
        case 1: ::md::swave_saw::trigger(*reinterpret_cast<::md::swave_saw::State*>(state.bytes), common); break;
        case 2: ::md::swave_pulse::trigger(*reinterpret_cast<::md::swave_pulse::State*>(state.bytes), common); break;
        case 3: ::md::swave_ens::trigger(*reinterpret_cast<::md::swave_ens::State*>(state.bytes), common); break;
        case 4: ::md::fmpstat::trigger(*reinterpret_cast<::md::fmpstat::State*>(state.bytes), common); break;
        case 5: ::md::fmppar::trigger(*reinterpret_cast<::md::fmppar::State*>(state.bytes), common); break;
        case 6: ::md::fmpdyn::trigger(*reinterpret_cast<::md::fmpdyn::State*>(state.bytes), common); break;
        case 7: ::md::vo_6::trigger(*reinterpret_cast<::md::vo_6::State*>(state.bytes), common); break;
        default: break;
    }
}

void mnmRender(int index, MnmState& state, ::md::Common& common,
               opxy::Output out, const opxy::i32* params, opxy::Pitch pitch) {
    switch (index) {
        case 0: ::md::sid_6581::render(*reinterpret_cast<::md::sid_6581::State*>(state.bytes), common, out, params, pitch); break;
        case 1: ::md::swave_saw::render(*reinterpret_cast<::md::swave_saw::State*>(state.bytes), common, out, params, pitch); break;
        case 2: ::md::swave_pulse::render(*reinterpret_cast<::md::swave_pulse::State*>(state.bytes), common, out, params, pitch); break;
        case 3: ::md::swave_ens::render(*reinterpret_cast<::md::swave_ens::State*>(state.bytes), common, out, params, pitch); break;
        case 4: ::md::fmpstat::render(*reinterpret_cast<::md::fmpstat::State*>(state.bytes), common, out, params, pitch); break;
        case 5: ::md::fmppar::render(*reinterpret_cast<::md::fmppar::State*>(state.bytes), common, out, params, pitch); break;
        case 6: ::md::fmpdyn::render(*reinterpret_cast<::md::fmpdyn::State*>(state.bytes), common, out, params, pitch); break;
        case 7: ::md::vo_6::render(*reinterpret_cast<::md::vo_6::State*>(state.bytes), common, out, params, pitch); break;
        default: break;
    }
}

}  // namespace mnm
}  // namespace expander
