#include "StrataModule.h"
#include "ParameterMap.h"

#include <algorithm>
#include <cmath>

namespace expander {

static const char* const kBankNames[8] = {"ANALOG","HARMONIC","FORMANT","FM SWEEP","BELL","PPG BIT","SYNC","CHORD"};

StrataModule::StrataModule() {
    voices_.resize(8);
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
    if (index==9) dec_ = (float)normToValue(specs_[9], norm_[9]);
    if (index==10) sus_ = (float)normToValue(specs_[10], norm_[10]);
    if (index==11) rel_ = (float)normToValue(specs_[11], norm_[11]);
    if (index==8) atk_ = (float)normToValue(specs_[8], norm_[8]);
}

void StrataModule::reset() {
    for (auto& v : voices_) { v.active=false; v.gate=false; v.env=0.0f; }
}

int StrataModule::dynamicChoiceCount(int slot) const {
    if (slot != 0) return 0;
    return library_ ? (int)library_->banks.size() : 8;
}
const char* StrataModule::dynamicChoiceLabel(int slot, int idx) const {
    if (slot != 0) return nullptr;
    if (!library_ || idx < 0 || idx >= (int)library_->banks.size()) return nullptr;
    return library_->banks[idx].name.c_str();
}

void StrataModule::process(const MidiEvent* events, int n, const float*, const float*,
                          float* L, float* R, int frames) {
    for (int i=0;i<n;++i) {
        if (events[i].type==MidiEvent::NoteOn && events[i].b>0) {
            // allocate voice
            int vi=-1;
            for (int v=0;v<(int)voices_.size();++v) if (!voices_[v].active) { vi=v; break; }
            if (vi<0) { // steal oldest
                vi=0; int oldest=voices_[0].age;
                for (int v=1;v<(int)voices_.size();++v) if (voices_[v].age>oldest){oldest=voices_[v].age;vi=v;}
            }
            voices_[vi].active=true; voices_[vi].gate=true;
            voices_[vi].note=events[i].a;
            voices_[vi].env=0.0f; // anti-click: ramp from current (0 if idle)
            voices_[vi].age=0;
        } else if (events[i].type==MidiEvent::NoteOff) {
            for (auto& v : voices_) if (v.active && v.note==events[i].a) v.gate=false;
        }
    }
    // check if any active
    bool anyActive=false;
    for (auto& v : voices_) if (v.active) anyActive=true;
    if (!anyActive) {
        for (int i=0;i<frames;++i){ L[i]=0; R[i]=0; }
        return;
    }
    int bank = (int)std::lround(normToValue(specs_[0], norm_[0]));
    bank = std::clamp(bank, 0, (int)library_->banks.size()-1);
    float pos = (float)normToValue(specs_[1], norm_[1]);
    float warp = (float)normToValue(specs_[2], norm_[2]);
    float fold = (float)normToValue(specs_[3], norm_[3]);
    float unison = (float)normToValue(specs_[4], norm_[4]);
    float sub = (float)normToValue(specs_[5], norm_[5]);
    float posEnv = (float)normToValue(specs_[6], norm_[6]);
    float tune = (float)normToValue(specs_[7], norm_[7]);
    float atk = (float)normToValue(specs_[8], norm_[8]);
    float dec = (float)normToValue(specs_[9], norm_[9]);
    float sus = (float)normToValue(specs_[10], norm_[10]);
    float rel = (float)normToValue(specs_[11], norm_[11]);
    float vol = (float)normToValue(specs_[15], norm_[15]);
    float volGain = (vol <= -59.9f) ? 0.0f : (float)std::pow(10.0, vol/20.0);
    float atkStep = 1.0f / (std::max(0.001f,atk)*(float)sr_);
    float decStep = 1.0f / (std::max(0.001f,dec)*(float)sr_);
    float relStep = 1.0f / (std::max(0.001f,rel)*(float)sr_);
    const auto& bankData = library_->banks[bank];
    mixL_.assign(frames,0.0f); mixR_.assign(frames,0.0f);
    float freq = 440.0f * powf(2.0f, (60 + (float)normToValue(specs_[7], norm_[7]) - 69.0f)/12.0f);
    for (int v=0; v<(int)voices_.size(); ++v) {
        if (!voices_[v].active) continue;
        float noteFreq = 440.0f * powf(2.0f, (voices_[v].note + (float)normToValue(specs_[7], norm_[7]) - 69.0f)/12.0f);
        float phaseInc = noteFreq / (float)sr_;
        float subInc = (noteFreq*0.5f) / (float)sr_;
        float detune = unison * 0.025f;
        for (int i=0;i<frames;++i) {
            // ADSR per sample
            if (voices_[v].gate) {
                voices_[v].env += atkStep;
                if (voices_[v].env >= 1.0f) voices_[v].env = 1.0f;
                // decay to sus
                if (voices_[v].env > sus_) {
                    voices_[v].env -= (1.0f - sus_) * (1.0f/(std::max(0.001f,dec_)*(float)sr_));
                    if (voices_[v].env < sus_) voices_[v].env = sus_;
                }
            } else {
                voices_[v].env -= voices_[v].env * (1.0f/(std::max(0.005f,rel_)*(float)sr_));
                if (voices_[v].env <= 1e-5f) { voices_[v].env = 0.0f; voices_[v].active = false; continue; }
            }
            float p = pos + posEnv * (voices_[v].env - 0.5f) * 0.5f;
            p = std::clamp(p, 0.0f, 1.0f);
            float fPos = p * 63.0f;
            int f0 = (int)fPos; int f1 = std::min(63, f0+1); float fFrac = fPos - (float)f0;
            float phase = voices_[v].phase;
            if (warp > 0.001f) phase = std::pow(phase, 1.0f + warp*2.5f);
            else if (warp < -0.001f) phase = 1.0f - std::pow(1.0f - phase, 1.0f + (-warp)*2.5f);
            phase = std::clamp(phase, 0.0f, 1.0f);
            float sPos = phase * 255.0f;
            int i0 = (int)sPos; int i1 = (i0+1)&255; float sFrac = sPos - (float)i0;
            float s0 = (1.0f-sFrac)*bankData.data[f0][i0] + sFrac*bankData.data[f0][i1];
            float s1 = (1.0f-sFrac)*bankData.data[f1][i0] + sFrac*bankData.data[f1][i1];
            float raw = (1.0f-fFrac)*s0 + fFrac*s1;
            if (fold > 0.001f) raw = sinf(raw * (1.0f + fold*3.5f));
            float subOsc = (sub > 0) ? sub * 0.3f * sinf(voices_[v].subPhase * 6.2831853f) : 0.0f;
            float s = raw + subOsc;
            if (unison > 0.001f) {
                s += 0.3f * unison * sinf((voices_[v].phase + detune) * 6.2831853f);
                s += 0.3f * unison * sinf((voices_[v].phase - detune) * 6.2831853f);
            }
            s *= voices_[v].env;
            mixL_[i] += s * 0.5f;
            mixR_[i] += s * 0.5f;
            if (unison > 0.001f) {
                mixL_[i] += 0.15f * unison * sinf((voices_[v].phase - detune) * 6.2831853f) * voices_[v].env;
                mixR_[i] += 0.15f * unison * sinf((voices_[v].phase + detune) * 6.2831853f) * voices_[v].env;
            }
            voices_[v].phase += phaseInc;
            if (voices_[v].phase >= 1.0f) voices_[v].phase -= 1.0f;
            voices_[v].subPhase += subInc;
            if (voices_[v].subPhase >= 1.0f) voices_[v].subPhase -= 1.0f;
        }
    }
    float cutoff = (float)normToValue(specs_[12], norm_[12]);
    float reso = (float)normToValue(specs_[13], norm_[13]);
    if (cutoff > 0.45f*(float)sr_) cutoff = 0.45f*(float)sr_;
    lpf_.setLowpass(sr_, cutoff, reso);
    for (int i=0;i<frames;++i) { float ss = lpf_.process(mixL_[i]); L[i]=ss*volGain; R[i]=ss*volGain; }
}

}  // namespace expander
