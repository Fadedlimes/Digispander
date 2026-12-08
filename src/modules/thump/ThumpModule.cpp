#include "ThumpModule.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {
namespace {

constexpr int kMachines = 5;
constexpr int kMachine0Defaults[8] = {40, 52, 44, 36, 0, 12, 0, 0};

std::array<ParamSpec, 16> buildSpecs(const char* const* names) {
    static const char* const kP[8] = {"P1", "P2", "P3", "P4", "P5", "P6", "P7", "P8"};
    std::array<ParamSpec, 16> s{};
    // Page A (0..7): Page B controls.
    s[0] = {"MACHINE", 16, 0.0, 4.0, 0.0, false, WidgetHint::Choice, names, kMachines};
    s[1] = {"DRIVE", 17, 0.0, 1.0, 0.0, false, WidgetHint::Drive, nullptr, 0};
    s[2] = {"HPF", 18, 20.0, 2000.0, 20.0, false, WidgetHint::Filter, nullptr, 0};
    s[3] = {"LPF", 19, 400.0, 20000.0, 20000.0, false, WidgetHint::Filter, nullptr, 0};
    s[4] = {"SRR", 20, 0.0, 1.0, 0.0, false, WidgetHint::Dial, nullptr, 0};
    s[5] = {"VEL SENS", 21, 0.0, 1.0, 0.5, false, WidgetHint::Dial, nullptr, 0};
    s[6] = {"PAN", 22, -1.0, 1.0, 0.0, true, WidgetHint::Bipolar, nullptr, 0};
    s[7] = {"VOL", 23, -60.0, 0.0, -2.0, false, WidgetHint::Level, nullptr, 0};
    // Page B (8..15): MD synthesis slots.
    for (int i = 0; i < 8; ++i)
        s[static_cast<size_t>(8 + i)] = {kP[i], 24 + i, 0.0, 127.0,
                                         static_cast<double>(kMachine0Defaults[i]), false,
                                         WidgetHint::Dial, nullptr, 0};
    return s;
}

}  // namespace

ThumpModule::ThumpModule() {
    for (int i = 0; i < kMachines; ++i) machineNames_[i] = md::mdMachineInfo(md::MdFamily::THUMP, i).label;
    specs_ = buildSpecs(machineNames_);
    for (int i = 0; i < 16; ++i) norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    runner_.setFamily(md::MdFamily::THUMP);
    runner_.setMachine(0);
    for (int i = 0; i < 8; ++i) runner_.setSlot(i, kMachine0Defaults[i]);
}

void ThumpModule::prepare(double sampleRate, int) { runner_.prepare(sampleRate); }

void ThumpModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 0) {
        const int m = choiceIndex(kMachines, norm_[0]);
        if (m != machine_) {
            machine_ = m;
            runner_.setMachine(m);
            for (int i = 0; i < 8; ++i)
                runner_.setSlot(i, static_cast<int>(std::lround(normToValue(specs_[static_cast<size_t>(8 + i)], norm_[static_cast<size_t>(8 + i)]))));
        }
    } else if (index >= 8) {
        runner_.setSlot(index - 8, static_cast<int>(std::lround(normToValue(specs_[static_cast<size_t>(index)], norm_[static_cast<size_t>(index)]))));
    }
}

void ThumpModule::reset() { runner_.reset(); }

bool ThumpModule::isParamSlotActive(int index, int machineChoice) const {
    if (index < 0 || index >= 16) return false;
    if (index < 8) return true;
    if (machineChoice < 0) machineChoice = 0;
    return (index - 8) < md::mdMachineInfo(md::MdFamily::THUMP, machineChoice).slotCount;
}

const char* ThumpModule::dynamicParamName(int index, int machineChoice) const {
    if (index < 0 || index >= 16) return "";
    if (index < 8) return params()[static_cast<size_t>(index)].name;
    if (machineChoice < 0) machineChoice = 0;
    const md::MdMachineInfo& info = md::mdMachineInfo(md::MdFamily::THUMP, machineChoice);
    return (index - 8) < info.slotCount ? info.slots[index - 8] : "";
}

void ThumpModule::process(const MidiEvent* events, int n, const float*, const float*,
                          float* L, float* R, int frames) {
    MidiEvent ev[256];
    int nn = std::min(n, 256);
    for (int k = 0; k < nn; ++k) ev[k] = events[k];
    for (int a = 1; a < nn; ++a) {
        const MidiEvent key = ev[a];
        int b = a - 1;
        while (b >= 0 && ev[b].sampleOffset > key.sampleOffset) { ev[b + 1] = ev[b]; --b; }
        ev[b + 1] = key;
    }
    const float velSens = static_cast<float>(norm_[5]);
    int pos = 0;
    int evt = 0;
    auto applyParams = [&]() {
        runner_.setDrive(static_cast<float>(norm_[1]));
        runner_.setPageB(static_cast<float>(normToValue(specs_[2], norm_[2])),
                         static_cast<float>(normToValue(specs_[3], norm_[3])),
                         static_cast<float>(norm_[4]),
                         static_cast<float>(normToValue(specs_[6], norm_[6])),
                         static_cast<float>(normToValue(specs_[7], norm_[7])));
    };
    while (evt < nn) {
        int off = ev[evt].sampleOffset;
        if (off < 0) off = 0;
        if (off > frames) off = frames;
        if (off > pos) {
            applyParams();
            runner_.process(L + pos, R + pos, off - pos);
            pos = off;
        }
        int lowestNote = -1;
        float maxVel = 0.0f;
        bool hasNote = false;
        int curOff = off;
        while (evt < nn && ev[evt].sampleOffset == curOff) {
            if (ev[evt].type == MidiEvent::NoteOn && ev[evt].b > 0) {
                if (!hasNote || ev[evt].a < lowestNote) lowestNote = ev[evt].a;
                float v = ev[evt].b / 127.0f;
                if (v > maxVel) maxVel = v;
                hasNote = true;
            }
            ++evt;
        }
        if (hasNote) {
            applyParams();
            runner_.trigger(machine_, lowestNote, maxVel, velSens);
        }
    }
    if (pos < frames) {
        applyParams();
        runner_.process(L + pos, R + pos, frames - pos);
    }
}

}  // namespace expander