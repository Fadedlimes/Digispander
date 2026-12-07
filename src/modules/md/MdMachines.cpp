#include "MdMachines.h"

#include "trx_bd.hpp"
#include "trx_b2.hpp"
#include "efm_bd.hpp"
#include "pi_bd.hpp"
#include "gnd_sn.hpp"

#include "trx_sd.hpp"
#include "efm_sd.hpp"
#include "pi_sd.hpp"
#include "trx_hat.hpp"
#include "efm_hh.hpp"
#include "pi_cymbal.hpp"
#include "trx_cy.hpp"
#include "efm_cy.hpp"
#include "trx_cp.hpp"
#include "efm_cp.hpp"
#include "trx_rs.hpp"
#include "efm_rs.hpp"
#include "pi_rs.hpp"
#include "trx_cb.hpp"
#include "efm_cb.hpp"
#include "trx_cl.hpp"
#include "trx_ma.hpp"
#include "pi_ma.hpp"
#include "gnd_ns.hpp"

namespace expander {
namespace md {
namespace {

#define SL(id, ...) static constexpr const char* const id##_n[8] = {__VA_ARGS__}
#define DF(id, ...) static constexpr int id##_d[8] = {__VA_ARGS__}

// ---- THUMP (5) ----
SL(t00, "PTCH", "DEC", "RAMP", "RDEC", "STRT", "NOIS", "HARM", "CLIP"); DF(t00, 40, 52, 44, 36, 0, 12, 0, 0);
SL(t01, "PTCH", "DEC", "RAMP", "HOLD", "TICK", "NOIS", "DIRT", "DIST"); DF(t01, 64, 60, 48, 20, 40, 10, 0, 0);
SL(t02, "PTCH", "DEC", "RAMP", "RDEC", "MOD", "MFRQ", "MDEC", "MFB"); DF(t02, 64, 50, 40, 40, 0, 64, 50, 0);
SL(t03, "PTCH", "DEC", "HARD", "HAMR", "TENS", "DAMP", "", ""); DF(t03, 64, 50, 64, 64, 40, 0, 0, 0);
SL(t09, "PTCH", "DEC", "RAMP", "RDEC", "", "", "", ""); DF(t09, 64, 50, 40, 40, 0, 0, 0, 0);

// ---- ALLOY (22) ----
SL(a00, "PTCH", "DEC", "BUMP", "BENV", "SNAP", "TONE", "TUNE", "CLIP"); DF(a00, 48, 50, 40, 30, 50, 64, 40, 0);
SL(a01, "PTCH", "DEC", "NOIS", "NDEC", "MOD", "MFRQ", "MDEC", "HPF"); DF(a01, 64, 50, 30, 40, 0, 64, 50, 0);
SL(a02, "PTCH", "DEC", "HARD", "RING", "TENS", "RVOL", "RDEC", ""); DF(a02, 64, 50, 64, 0, 40, 64, 40, 0);
SL(a03, "GAP", "DEC", "HPF", "LPF", "MTAL", "", "", ""); DF(a03, 0, 64, 0, 127, 64, 0, 0, 0);
SL(a04, "GAP", "DEC", "HPF", "LPF", "MTAL", "", "", ""); DF(a04, 32, 64, 0, 127, 64, 0, 0, 0);
SL(a05, "PTCH", "DEC", "TREM", "TFRQ", "MOD", "MFRQ", "MDEC", "FB"); DF(a05, 64, 50, 0, 64, 0, 64, 50, 0);
SL(a06, "PTCH", "DEC", "CLSN", "RING", "AG", "AU", "BR", "CLOS"); DF(a06, 64, 50, 0, 0, 64, 0, 64, 127);
SL(a07, "PTCH", "DEC", "HARD", "RING", "AG", "AU", "BR", "GRAB"); DF(a07, 64, 50, 64, 0, 64, 0, 64, 127);
SL(a08, "PTCH", "DEC", "HARD", "RING", "AG", "AU", "BR", "GRAB"); DF(a08, 64, 50, 64, 0, 64, 0, 64, 127);
SL(a09, "RICH", "DEC", "TOP", "TTUN", "SIZE", "PEAK", "", ""); DF(a09, 64, 64, 64, 64, 64, 64, 0, 0);
SL(a10, "PTCH", "DEC", "FB", "HPF", "MOD", "MFRQ", "MDEC", ""); DF(a10, 64, 50, 0, 0, 0, 64, 50, 0);
SL(a11, "CLPY", "TONE", "HARD", "RICH", "RATE", "ROOM", "RSIZ", "RTUN"); DF(a11, 80, 64, 64, 40, 64, 40, 50, 64);
SL(a12, "PTCH", "DEC", "CLPS", "CDEC", "MOD", "MFRQ", "MDEC", "HPF"); DF(a12, 64, 50, 64, 50, 0, 64, 50, 0);
SL(a13, "PTCH", "DEC", "DIST", "", "", "", "", ""); DF(a13, 64, 40, 0, 0, 0, 0, 0, 0);
SL(a14, "PTCH", "DEC", "MOD", "HPF", "SNAR", "SPTC", "SDEC", "SMOD"); DF(a14, 64, 50, 0, 0, 0, 64, 50, 0);
SL(a15, "PTCH", "DEC", "HARD", "RING", "RVOL", "RDEC", "", ""); DF(a15, 64, 50, 64, 0, 64, 40, 0, 0);
SL(a16, "PTCH", "DEC", "ENH", "DAMP", "TONE", "BUMP", "", ""); DF(a16, 64, 60, 40, 0, 64, 0, 0, 0);
SL(a17, "PTCH", "DEC", "SNAP", "FB", "MOD", "MFRQ", "MDEC", ""); DF(a17, 64, 50, 0, 0, 0, 64, 50, 0);
SL(a18, "PTCH", "DEC", "DUAL", "ENH", "TUNE", "CLIC", "", ""); DF(a18, 64, 40, 0, 40, 0, 0, 0, 0);
SL(a19, "ATT", "SUS", "REV", "DAMP", "RATL", "RTYP", "TONE", "HARD"); DF(a19, 0, 40, 0, 0, 40, 0, 64, 64);
SL(a20, "GRNS", "DEC", "GLEN", "SIZE", "HARD", "", "", ""); DF(a20, 64, 50, 40, 64, 64, 0, 0, 0);
SL(a21, "DEC", "", "", "", "", "", "", ""); DF(a21, 50, 0, 0, 0, 0, 0, 0, 0);

// Immutable, thread-safe tables. ALLOY order is fixed by the Phase 2B contract.
static constexpr MdMachineInfo kThump[] = {
    {"TRX-BD", 8, t00_n, t00_d, 1.00f}, {"TRX-B2", 8, t01_n, t01_d, 1.00f},
    {"EFM-BD", 8, t02_n, t02_d, 2.00f}, {"PI-BD", 6, t03_n, t03_d, 1.18f},
    {"GND-SN", 4, t09_n, t09_d, 2.00f},
};

static constexpr MdMachineInfo kAlloy[] = {
    {"TRX-SD", 8, a00_n, a00_d, 1.00f}, {"EFM-SD", 8, a01_n, a01_d, 1.72f},
    {"PI-SD", 7, a02_n, a02_d, 1.00f},  {"TRX-CH", 5, a03_n, a03_d, 1.00f},
    {"TRX-OH", 5, a04_n, a04_d, 1.00f}, {"EFM-HH", 8, a05_n, a05_d, 1.53f},
    {"PI-HH", 8, a06_n, a06_d, 1.00f},  {"TRX-CY", 6, a09_n, a09_d, 1.69f},
    {"EFM-CY", 7, a10_n, a10_d, 2.00f}, {"PI-RC", 8, a07_n, a07_d, 1.14f},
    {"PI-CC", 8, a08_n, a08_d, 1.00f},  {"TRX-CP", 8, a11_n, a11_d, 1.00f},
    {"EFM-CP", 8, a12_n, a12_d, 2.00f}, {"TRX-RS", 3, a13_n, a13_d, 1.00f},
    {"EFM-RS", 8, a14_n, a14_d, 1.72f}, {"PI-RS", 6, a15_n, a15_d, 1.00f},
    {"TRX-CB", 6, a16_n, a16_d, 1.12f}, {"EFM-CB", 7, a17_n, a17_d, 2.00f},
    {"TRX-CL", 6, a18_n, a18_d, 1.00f}, {"TRX-MA", 8, a19_n, a19_d, 1.00f},
    {"PI-MA", 5, a20_n, a20_d, 1.05f},  {"GND-NS", 1, a21_n, a21_d, 1.89f},
};

#undef SL
#undef DF

}  // namespace

int mdFamilyCount(MdFamily family) {
    return family == MdFamily::THUMP ? (int)(sizeof kThump / sizeof kThump[0])
                                     : (int)(sizeof kAlloy / sizeof kAlloy[0]);
}

const MdMachineInfo& mdMachineInfo(MdFamily family, int index) {
    static constexpr MdMachineInfo kBad = {"NONE", 0, nullptr, nullptr, 1.0f};
    if (family == MdFamily::THUMP) {
        if (index >= 0 && index < (int)(sizeof kThump / sizeof kThump[0])) return kThump[index];
    } else {
        if (index >= 0 && index < (int)(sizeof kAlloy / sizeof kAlloy[0])) return kAlloy[index];
    }
    return kBad;
}

// ---- unified dispatcher (no heap, no std::function) ----
#define MD_RESET(NS) { auto* st = reinterpret_cast<::md::NS::State*>(&state); ::md::NS::reset(*st, common, owner); }
#define MD_TRIG(NS)  { auto* st = reinterpret_cast<::md::NS::State*>(&state); ::md::NS::trigger(*st, common); }
#define MD_RENDER(NS) { auto* st = reinterpret_cast<::md::NS::State*>(&state); ::md::NS::render(*st, common, out, params, pitch); }

void mdReset(MdFamily family, int index, MdState& state, ::md::Common& common, unsigned owner) {
    if (family == MdFamily::THUMP) {
        switch (index) {
            case 0: MD_RESET(trx_bd) break; case 1: MD_RESET(trx_b2) break;
            case 2: MD_RESET(efm_bd) break; case 3: MD_RESET(pi_bd) break;
            case 4: MD_RESET(gnd_sn) break;
        }
    } else {
        switch (index) {
            case 0: MD_RESET(trx_sd) break; case 1: MD_RESET(efm_sd) break;
            case 2: MD_RESET(pi_sd) break;  case 3: MD_RESET(trx_ch) break;
            case 4: MD_RESET(trx_oh) break; case 5: MD_RESET(efm_hh) break;
            case 6: MD_RESET(pi_hh) break;  case 7: MD_RESET(trx_cy) break;
            case 8: MD_RESET(efm_cy) break; case 9: MD_RESET(pi_rc) break;
            case 10: MD_RESET(pi_cc) break; case 11: MD_RESET(trx_cp) break;
            case 12: MD_RESET(efm_cp) break; case 13: MD_RESET(trx_rs) break;
            case 14: MD_RESET(efm_rs) break; case 15: MD_RESET(pi_rs) break;
            case 16: MD_RESET(trx_cb) break; case 17: MD_RESET(efm_cb) break;
            case 18: MD_RESET(trx_cl) break; case 19: MD_RESET(trx_ma) break;
            case 20: MD_RESET(pi_ma) break;  case 21: MD_RESET(gnd_ns) break;
        }
    }
}

void mdTrigger(MdFamily family, int index, MdState& state, ::md::Common& common) {
    if (family == MdFamily::THUMP) {
        switch (index) {
            case 0: MD_TRIG(trx_bd) break; case 1: MD_TRIG(trx_b2) break;
            case 2: MD_TRIG(efm_bd) break; case 3: MD_TRIG(pi_bd) break;
            case 4: MD_TRIG(gnd_sn) break;
        }
    } else {
        switch (index) {
            case 0: MD_TRIG(trx_sd) break; case 1: MD_TRIG(efm_sd) break;
            case 2: MD_TRIG(pi_sd) break;  case 3: MD_TRIG(trx_ch) break;
            case 4: MD_TRIG(trx_oh) break; case 5: MD_TRIG(efm_hh) break;
            case 6: MD_TRIG(pi_hh) break;  case 7: MD_TRIG(trx_cy) break;
            case 8: MD_TRIG(efm_cy) break; case 9: MD_TRIG(pi_rc) break;
            case 10: MD_TRIG(pi_cc) break; case 11: MD_TRIG(trx_cp) break;
            case 12: MD_TRIG(efm_cp) break; case 13: MD_TRIG(trx_rs) break;
            case 14: MD_TRIG(efm_rs) break; case 15: MD_TRIG(pi_rs) break;
            case 16: MD_TRIG(trx_cb) break; case 17: MD_TRIG(efm_cb) break;
            case 18: MD_TRIG(trx_cl) break; case 19: MD_TRIG(trx_ma) break;
            case 20: MD_TRIG(pi_ma) break;  case 21: MD_TRIG(gnd_ns) break;
        }
    }
}

void mdRender(MdFamily family, int index, MdState& state, ::md::Common& common,
              opxy::Output out, const opxy::i32* params, opxy::Pitch pitch) {
    if (family == MdFamily::THUMP) {
        switch (index) {
            case 0: MD_RENDER(trx_bd) break; case 1: MD_RENDER(trx_b2) break;
            case 2: MD_RENDER(efm_bd) break; case 3: MD_RENDER(pi_bd) break;
            case 4: MD_RENDER(gnd_sn) break;
        }
    } else {
        switch (index) {
            case 0: MD_RENDER(trx_sd) break; case 1: MD_RENDER(efm_sd) break;
            case 2: MD_RENDER(pi_sd) break;  case 3: MD_RENDER(trx_ch) break;
            case 4: MD_RENDER(trx_oh) break; case 5: MD_RENDER(efm_hh) break;
            case 6: MD_RENDER(pi_hh) break;  case 7: MD_RENDER(trx_cy) break;
            case 8: MD_RENDER(efm_cy) break; case 9: MD_RENDER(pi_rc) break;
            case 10: MD_RENDER(pi_cc) break; case 11: MD_RENDER(trx_cp) break;
            case 12: MD_RENDER(efm_cp) break; case 13: MD_RENDER(trx_rs) break;
            case 14: MD_RENDER(efm_rs) break; case 15: MD_RENDER(pi_rs) break;
            case 16: MD_RENDER(trx_cb) break; case 17: MD_RENDER(efm_cb) break;
            case 18: MD_RENDER(trx_cl) break; case 19: MD_RENDER(trx_ma) break;
            case 20: MD_RENDER(pi_ma) break;  case 21: MD_RENDER(gnd_ns) break;
        }
    }
}

#undef MD_RESET
#undef MD_TRIG
#undef MD_RENDER

}  // namespace md
}  // namespace expander