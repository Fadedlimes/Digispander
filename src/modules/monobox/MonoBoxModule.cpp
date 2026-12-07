#include "MonoBoxModule.h"

#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {
namespace {

static const char* const kMnmNames[8] = {
    "SID-6581","SW-SAW","SW-PLS","SW-ENS","FM-STAT","FM-PAR","FM-DYN","VO-6"
};

std::array<ParamSpec, 16> buildSpecs(const char* const* names) {
    std::array<ParamSpec, 16> s{};
    s[0] = {"MACHINE", 16, 0.0, 7.0, 0.0, false, WidgetHint::Choice, names, 8};
    const int sidDef[7] = {32,0,0,38,0,0,64};
    static const char* const kP[7] = {"P1","P2","P3","P4","P5","P6","P7"};
    for (int i = 0; i < 7; ++i)
        s[static_cast<size_t>(1+i)] = {kP[i], 17+i, 0.0, 127.0, static_cast<double>(sidDef[i]), false, WidgetHint::Dial, nullptr, 0};
    s[8]  = {"ATK",    24, 0.002, 2.5, 0.005, false, WidgetHint::Envelope, nullptr, 0};
    s[9]  = {"DEC",    25, 0.01,  3.0, 0.35,  false, WidgetHint::Envelope, nullptr, 0};
    s[10] = {"SUS",    26, 0.0,   1.0, 0.7,   false, WidgetHint::Envelope, nullptr, 0};
    s[11] = {"REL",    27, 0.005, 4.0, 0.15,  false, WidgetHint::Envelope, nullptr, 0};
    s[12] = {"CUTOFF", 28, 40.0,  18000.0, 18000.0, false, WidgetHint::Filter, nullptr, 0};
    s[13] = {"RESO",   29, 0.5,   8.5, 0.7,   false, WidgetHint::Filter,   nullptr, 0};
    s[14] = {"GLIDE",  30, 0.0,   0.5, 0.0,   false, WidgetHint::Dial,     nullptr, 0};
    s[15] = {"VOL",    31, -60.0, 0.0, -4.0,  false, WidgetHint::Level,    nullptr, 0};
    return s;
}

}  // namespace

MonoBoxModule::MonoBoxModule() {
    for (int i = 0; i < 8; ++i) machineNames_[i] = mnm::mnmMachineInfo(i).label;
    specs_ = buildSpecs(machineNames_);
    for (int i = 0; i < 16; ++i) norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    runner_.setMachine(0);
    for (int i = 0; i < 7; ++i)
        runner_.setSlot(i, static_cast<int>(std::lround(normToValue(specs_[static_cast<size_t>(1+i)], norm_[static_cast<size_t>(1+i)]))));
}

void MonoBoxModule::prepare(double sampleRate, int) { runner_.prepare(sampleRate); }

void MonoBoxModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 0) {
        const int m = choiceIndex(8, norm_[0]);
        if (m != machine_) {
            machine_ = m;
            runner_.setMachine(m);
            for (int i = 0; i < 7; ++i)
                runner_.setSlot(i, static_cast<int>(std::lround(normToValue(specs_[static_cast<size_t>(1+i)], norm_[static_cast<size_t>(1+i)]))));
        }
    } else if (index >= 1 && index <= 7) {
        runner_.setSlot(index - 1, static_cast<int>(std::lround(normToValue(specs_[static_cast<size_t>(index)], norm_[static_cast<size_t>(index)]))));
    } else {
        float atk = static_cast<float>(normToValue(specs_[8], norm_[8]));
        float dec = static_cast<float>(normToValue(specs_[9], norm_[9]));
        float sus = static_cast<float>(normToValue(specs_[10], norm_[10]));
        float rel = static_cast<float>(normToValue(specs_[11], norm_[11]));
        float cut = static_cast<float>(normToValue(specs_[12], norm_[12]));
        float reso = static_cast<float>(normToValue(specs_[13], norm_[13]));
        float glide = static_cast<float>(normToValue(specs_[14], norm_[14]));
        float vol = static_cast<float>(normToValue(specs_[15], norm_[15]));
        runner_.setPageB(atk, dec, sus, rel, cut, reso, glide, vol);
    }
}

void MonoBoxModule::reset() { runner_.reset(); }

bool MonoBoxModule::isParamSlotActive(int index, int machineChoice) const {
    if (index < 0 || index >= 16) return false;
    if (index == 4 && machineChoice == 1) return false; // SW-SAW SPARE
    return true;
}

const char* MonoBoxModule::dynamicParamName(int index, int machineChoice) const {
    if (index < 0 || index >= 16) return "";
    if (index < 1 || index > 7) return params()[index].name;
    (void)machineChoice;
    const mnm::MnmMachineInfo& info = mnm::mnmMachineInfo(machineChoice < 0 ? 0 : machineChoice);
    return info.slots[index - 1];
}

void MonoBoxModule::process(const MidiEvent* events, int n, const float*, const float*,
                            float* L, float* R, int frames) {
    const float velSens = 0.5f;
    const float glide = static_cast<float>(normToValue(specs_[14], norm_[14]));
    for (int i = 0; i < n; ++i) {
        if (events[i].type == MidiEvent::NoteOn && events[i].b > 0)
            runner_.trigger(machine_, events[i].a, events[i].b / 127.0f, velSens, glide);
        else if (events[i].type == MidiEvent::NoteOff)
            runner_.noteOff(events[i].a);
    }
    float atk = static_cast<float>(normToValue(specs_[8], norm_[8]));
    float dec = static_cast<float>(normToValue(specs_[9], norm_[9]));
    float sus = static_cast<float>(normToValue(specs_[10], norm_[10]));
    float rel = static_cast<float>(normToValue(specs_[11], norm_[11]));
    float cut = static_cast<float>(normToValue(specs_[12], norm_[12]));
    float reso = static_cast<float>(normToValue(specs_[13], norm_[13]));
    float vol = static_cast<float>(normToValue(specs_[15], norm_[15]));
    runner_.setPageB(atk, dec, sus, rel, cut, reso, glide, vol);
    runner_.process(L, R, frames);
}

}  // namespace expander
