#include "StrataModule.h"
#include "ParameterMap.h"

#include <cmath>

namespace expander {

StrataModule::StrataModule() {
    const char* const kEngines[1] = {"STRATA"};
    specs_[0] = {"BANK", 16, 0.0, 7.0, 0.0, false, WidgetHint::Choice, nullptr, 8};
    // We'll fill choices manually? ParamSpec has choices pointer. Use static array.
    static const char* const kBankNames[8] = {"ANALOG","HARMONIC","FORMANT","FM SWEEP","BELL","PPG BIT","SYNC","CHORD"};
    specs_[0] = {"BANK", 16, 0.0, 7.0, 0.0, false, WidgetHint::Choice, kBankNames, 8};
    specs_[1] = {"POS", 17, 0.0, 1.0, 0.25, false, WidgetHint::Dial, nullptr, 0};
    specs_[2] = {"WARP", 18, -1.0, 1.0, 0.0, true, WidgetHint::Bipolar, nullptr, 0};
    specs_[3] = {"FOLD", 19, 0.0, 1.0, 0.0, false, WidgetHint::Dial, nullptr, 0};
    specs_[4] = {"UNISON", 20, 0.0, 1.0, 0.2, false, WidgetHint::Dial, nullptr, 0};
    specs_[5] = {"SUB", 21, 0.0, 1.0, 0.25, false, WidgetHint::Dial, nullptr, 0};
    specs_[6] = {"POS ENV", 22, -1.0, 1.0, 0.25, true, WidgetHint::Bipolar, nullptr, 0};
    specs_[7] = {"TUNE", 23, -24.0, 24.0, 0.0, true, WidgetHint::Bipolar, nullptr, 0};
    specs_[8] = {"ATK", 78, 0.001, 3.0, 0.008, false, WidgetHint::Envelope, nullptr, 0};
    specs_[9] = {"DEC", 79, 0.01, 4.0, 0.6, false, WidgetHint::Envelope, nullptr, 0};
    specs_[10]= {"SUS", 80, 0.0, 1.0, 0.75, false, WidgetHint::Envelope, nullptr, 0};
    specs_[11]= {"REL", 81, 0.005, 5.0, 0.35, false, WidgetHint::Envelope, nullptr, 0};
    specs_[12]= {"CUTOFF", 82, 40.0, 20000.0, 18000.0, false, WidgetHint::Filter, nullptr, 0};
    specs_[13]= {"RESO", 83, 0.5, 8.5, 0.7, false, WidgetHint::Filter, nullptr, 0};
    specs_[14]= {"ENVMOD", 84, -1.0, 1.0, 0.2, true, WidgetHint::Bipolar, nullptr, 0};
    specs_[15]= {"VOL", 85, -60.0, 0.0, -3.0, false, WidgetHint::Level, nullptr, 0};
    for (int i=0;i<16;++i) norm_[i]=valueToNorm(specs_[i], specs_[i].def);
}

void StrataModule::prepare(double sampleRate, int) { sr_ = sampleRate; }

void StrataModule::setParam(int index, double norm) {
    if (index<0||index>=16) return;
    norm_[index]=std::clamp(norm,0.0,1.0);
}

void StrataModule::reset() {}

int StrataModule::dynamicChoiceCount(int slot) const {
    if (slot != 0) return 0;
    auto lib = library_.next ? library_.next : std::make_shared<const strata::WavetableLibrary>(library_);
    return 8 + (int)lib->banks.size() - 8; // built-in 8 + user
}
const char* StrataModule::dynamicChoiceLabel(int slot, int idx) const {
    if (slot != 0) return nullptr;
    static char buf[32];
    if (idx < 8) { const char* names[8]={"ANALOG","HARMONIC","FORMANT","FM SWEEP","BELL","PPG BIT","SYNC","CHORD"}; return names[idx]; }
    return "USER";
}

void StrataModule::process(const MidiEvent* events, int n, const float*, const float*,
                          float* L, float* R, int frames) {
    for (int i=0;i<n;++i) {
        if (events[i].type==MidiEvent::NoteOn && events[i].b>0) note_ = events[i].a;
    }
    int bank = (int)std::lround(normToValue(specs_[0], norm_[0]));
    bank = std::clamp(bank, 0, 7);
    float pos = (float)normToValue(specs_[1], norm_[1]);
    const auto& bankData = library_.banks[bank];
    mixL_.assign(frames, 0.0f); mixR_.assign(frames, 0.0f);
    for (int i=0;i<frames;++i) {
        int frame = (int)(pos * (strata::WavetableBank::kFrames-1));
        frame = std::clamp(frame, 0, strata::WavetableBank::kFrames-1);
        int idx = (int)((float)i / frames * strata::WavetableBank::kSamples) % strata::WavetableBank::kSamples;
        float s = bankData.data[frame][idx];
        mixL_[i] = s; mixR_[i] = s;
    }
    float vol = (float)normToValue(specs_[15], norm_[15]);
    float volGain = (vol <= -59.9f) ? 0.0f : (float)std::pow(10.0, vol/20.0);
    for (int i=0;i<frames;++i) { L[i]=mixL_[i]*volGain; R[i]=mixR_[i]*volGain; }
}

}  // namespace expander
