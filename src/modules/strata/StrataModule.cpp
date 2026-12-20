#include "StrataModule.h"
#include "ParameterMap.h"

#include <algorithm>
#include <cmath>

namespace expander {

static const char* const kBankNames[16] = {"ANALOG","HARMONIC","FORMANT","FM SWEEP","BELL","PPG BIT","SYNC","CHORD","AK CELLO","AK EPIANO","AK VOICE","AK CHIP","WE RESO","WE SAW","WE JUNO","WE LP"};

StrataModule::StrataModule() {
    voices_.resize(8);
    specs_[0] = {"BANK", 16, 0.0, 15.0, 0.0, false, WidgetHint::Choice, kBankNames, 16};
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
    specs_[12]= {"CUTOFF", 82, 20.0, 18000.0, 18000.0, false, WidgetHint::Filter, nullptr, 0};
    specs_[13]= {"RESO", 83, 0.5, 8.5, 0.7, false, WidgetHint::Filter, nullptr, 0};
    specs_[14]= {"ENVMOD", 84, -1.0, 1.0, 0.2, true, WidgetHint::Bipolar, nullptr, 0};
    specs_[15]= {"VOL", 85, -60.0, 0.0, -3.0, false, WidgetHint::Level, nullptr, 0};
    for (int i=0;i<16;++i) norm_[i]=valueToNorm(specs_[i], specs_[i].def);
    posSmooth_ = (float)normToValue(specs_[1], norm_[1]);
    float vol = (float)normToValue(specs_[15], norm_[15]);
    volGainSmooth_ = (vol <= -59.9f) ? 0.0f : (float)std::pow(10.0, vol/20.0);
    volGain_ = volGainSmooth_;
    cutoffSmooth_ = (float)std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resoSmooth_ = (float)normToValue(specs_[13], norm_[13]);
    svfIc1L_ = svfIc2L_ = svfIc1R_ = svfIc2R_ = 0.0f;
    cutoffSmooth_ = (float)std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resoSmooth_ = (float)normToValue(specs_[13], norm_[13]);
    svfIc1L_ = svfIc2L_ = svfIc1R_ = svfIc2R_ = 0.0f;
}

void StrataModule::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    int sz = std::max(maxBlock, 256);
    if ((int)mixL_.size() < sz) { mixL_.assign(sz, 0.0f); mixR_.assign(sz, 0.0f); }
    if ((int)posBuf_.size() < sz) posBuf_.assign(sz, 0.0f);
    posSmooth_ = (float)normToValue(specs_[1], norm_[1]);
    float vol = (float)normToValue(specs_[15], norm_[15]);
    volGainSmooth_ = (vol <= -59.9f) ? 0.0f : (float)std::pow(10.0, vol/20.0);
    volGain_ = volGainSmooth_;
    cutoffSmooth_ = (float)std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resoSmooth_ = (float)normToValue(specs_[13], norm_[13]);
    svfIc1L_ = svfIc2L_ = svfIc1R_ = svfIc2R_ = 0.0f;
    cutoffSmooth_ = (float)std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resoSmooth_ = (float)normToValue(specs_[13], norm_[13]);
    svfIc1L_ = svfIc2L_ = svfIc1R_ = svfIc2R_ = 0.0f;
    atk_ = (float)normToValue(specs_[8], norm_[8]);
    dec_ = (float)normToValue(specs_[9], norm_[9]);
    sus_ = (float)normToValue(specs_[10], norm_[10]);
    rel_ = (float)normToValue(specs_[11], norm_[11]);
}

void StrataModule::setParam(int index, double norm) {
    if (index<0||index>=16) return;
    norm_[index]=std::clamp(norm,0.0,1.0);
    if (index==8) atk_ = (float)normToValue(specs_[8], norm_[8]);
    if (index==9) dec_ = (float)normToValue(specs_[9], norm_[9]);
    if (index==10) sus_ = (float)normToValue(specs_[10], norm_[10]);
    if (index==11) rel_ = (float)normToValue(specs_[11], norm_[11]);
}

void StrataModule::reset() {
    for (auto& v : voices_) { v.active=false; v.gate=false; v.env=0.0f; v.phase=0.0f; v.subPhase=0.0f; v.uniPhaseL=0.0f; v.uniPhaseR=0.0f; v.age=0; }
    posSmooth_ = (float)normToValue(specs_[1], norm_[1]);
    float vol = (float)normToValue(specs_[15], norm_[15]);
    volGainSmooth_ = (vol <= -59.9f) ? 0.0f : (float)std::pow(10.0, vol/20.0);
    volGain_ = volGainSmooth_;
    cutoffSmooth_ = (float)std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resoSmooth_ = (float)normToValue(specs_[13], norm_[13]);
    svfIc1L_ = svfIc2L_ = svfIc1R_ = svfIc2R_ = 0.0f;
    cutoffSmooth_ = (float)std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resoSmooth_ = (float)normToValue(specs_[13], norm_[13]);
    svfIc1L_ = svfIc2L_ = svfIc1R_ = svfIc2R_ = 0.0f;
}

int StrataModule::dynamicChoiceCount(int slot) const {
    if (slot != 0) return 0;
    auto lib = std::atomic_load(&library_);
    return lib ? (int)lib->banks.size() : 8;
}
const char* StrataModule::dynamicChoiceLabel(int slot, int idx) const {
    if (slot != 0) return nullptr;
    auto lib = std::atomic_load(&library_);
    if (!lib || idx < 0 || idx >= (int)lib->banks.size()) return nullptr;
    return lib->banks[idx].name.c_str();
}

void StrataModule::process(const MidiEvent* events, int n, const float*, const float*,
                          float* L, float* R, int frames) {
    auto lib = std::atomic_load(&library_);
    if (!lib || lib->banks.empty()) {
        for (int i=0;i<frames;++i){ L[i]=0; R[i]=0; }
        return;
    }
    for (int i=0;i<n;++i) {
        if (events[i].type==MidiEvent::NoteOn && events[i].b>0) {
            int vi=-1;
            for (int v=0;v<(int)voices_.size();++v) if (!voices_[v].active) { vi=v; break; }
            if (vi<0) {
                vi=0; int oldest=voices_[0].age;
                for (int v=1;v<(int)voices_.size();++v) if (voices_[v].age>oldest){oldest=voices_[v].age;vi=v;}
            }
            voices_[vi].active=true; voices_[vi].gate=true;
            voices_[vi].note=events[i].a;
            voices_[vi].env=0.0f;
            voices_[vi].phase=0.0f;
            voices_[vi].subPhase=0.0f;
            voices_[vi].uniPhaseL=0.0f;
            voices_[vi].uniPhaseR=0.0f;
            voices_[vi].age=0;
        } else if (events[i].type==MidiEvent::NoteOff) {
            for (auto& v : voices_) if (v.active && v.note==events[i].a) v.gate=false;
        }
    }
    bool anyActive=false;
    for (auto& v : voices_) if (v.active) anyActive=true;
    if (!anyActive) {
        for (int i=0;i<frames;++i){ L[i]=0; R[i]=0; }
        return;
    }
    int bankCount = (int)lib->banks.size();
    int bank = (bankCount > 1) ? std::clamp((int)std::lround(norm_[0] * double(bankCount - 1)), 0, bankCount - 1) : 0;
    float posTarget = (float)normToValue(specs_[1], norm_[1]);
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
    float volTarget = (vol <= -59.9f) ? 0.0f : (float)std::pow(10.0, vol/20.0);
    float cutoffBase = (float)std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    float reso = (float)normToValue(specs_[13], norm_[13]);
    float envMod = (float)normToValue(specs_[14], norm_[14]);
    float atkStep = 1.0f / (std::max(0.001f,atk)*(float)sr_);
    float decStep = 1.0f / (std::max(0.001f,dec)*(float)sr_);
    float relStep = 1.0f / (std::max(0.001f,rel)*(float)sr_);
    float posCoeff = 1.0f - std::exp(-1.0f / (0.007f * (float)sr_));
    float volCoeff = 1.0f - std::exp(-1.0f / (0.007f * (float)sr_));
    const auto& bankData = lib->banks[bank];
    if ((int)mixL_.size() < frames) { mixL_.assign(frames,0.0f); mixR_.assign(frames,0.0f); }
    std::fill_n(mixL_.data(), frames, 0.0f);
    std::fill_n(mixR_.data(), frames, 0.0f);
    // Pre-compute smoothed POS once per sample (voice-count independent).
    for (int i = 0; i < frames; ++i) {
        posSmooth_ += (posTarget - posSmooth_) * posCoeff;
        posBuf_[static_cast<size_t>(i)] = posSmooth_;
    }
    float maxEnv = 0.0f;
    for (int v=0; v<(int)voices_.size(); ++v) {
        if (!voices_[v].active) continue;
        float noteFreq = 440.0f * powf(2.0f, (voices_[v].note + tune - 69.0f)/12.0f);
        float phaseInc = noteFreq / (float)sr_;
        float subInc = (noteFreq*0.5f) / (float)sr_;
        float detune = unison * 0.025f;
        for (int i=0;i<frames;++i) {
            if (voices_[v].gate) {
                voices_[v].env += atkStep;
                if (voices_[v].env >= 1.0f) voices_[v].env = 1.0f;
                if (voices_[v].env > sus_) {
                    voices_[v].env -= (1.0f - sus_) * (1.0f/(std::max(0.001f,dec_)*(float)sr_));
                    if (voices_[v].env < sus_) voices_[v].env = sus_;
                }
            } else {
                voices_[v].env -= voices_[v].env * (1.0f/(std::max(0.005f,rel_)*(float)sr_));
                if (voices_[v].env <= 1e-5f) { voices_[v].env = 0.0f; voices_[v].active = false; continue; }
            }
            if (voices_[v].env > maxEnv) maxEnv = voices_[v].env;
            float p = posBuf_[static_cast<size_t>(i)] + posEnv * (voices_[v].env - 0.5f) * 0.5f;
            p = std::clamp(p, 0.0f, 1.0f);
            float fPos = p * 63.0f;
            int f0 = (int)fPos; int f1 = std::min(63, f0+1); float fFrac = fPos - (float)f0;
            float phase = voices_[v].phase;
            if (warp > 0.001f) phase = std::pow(phase, 1.0f + warp*2.5f);
            else if (warp < -0.001f) phase = 1.0f - std::pow(1.0f - phase, 1.0f + (-warp)*2.5f);
            phase = std::clamp(phase, 0.0f, 1.0f);
            float sPos = phase * (float)strata::WavetableBank::kSamples;
            int i0 = ((int)sPos) & 255; int i1w = (i0 + 1) & 255; float sFrac = sPos - std::floor(sPos);
            float s0 = (1.0f-sFrac)*bankData.data[f0][i0] + sFrac*bankData.data[f0][i1w];
            float s1 = (1.0f-sFrac)*bankData.data[f1][i0] + sFrac*bankData.data[f1][i1w];
            float raw = (1.0f-fFrac)*s0 + fFrac*s1;
            if (fold > 0.001f) raw = sinf(raw * (1.0f + fold*3.5f));
            float subOsc = (sub > 0) ? sub * 0.3f * sinf(voices_[v].subPhase * 6.2831853f) : 0.0f;
            float s = raw + subOsc;
            float rawL = 0.0f, rawR = 0.0f;
            if (unison > 0.001f) {
                voices_[v].uniPhaseL += phaseInc * (1.0f - detune);
                if (voices_[v].uniPhaseL >= 1.0f) voices_[v].uniPhaseL -= 1.0f;
                voices_[v].uniPhaseR += phaseInc * (1.0f + detune);
                if (voices_[v].uniPhaseR >= 1.0f) voices_[v].uniPhaseR -= 1.0f;
                float phL = voices_[v].uniPhaseL;
                if (warp > 0.001f) phL = std::pow(phL, 1.0f + warp*2.5f);
                else if (warp < -0.001f) phL = 1.0f - std::pow(1.0f - phL, 1.0f + (-warp)*2.5f);
                phL = std::clamp(phL, 0.0f, 1.0f);
                float spL = phL * (float)strata::WavetableBank::kSamples;
                int i0L = ((int)spL) & 255; int i1L = (i0L+1)&255; float sfL = spL - std::floor(spL);
                float s0L = (1-sfL)*bankData.data[f0][i0L] + sfL*bankData.data[f0][i1L];
                float s1L = (1-sfL)*bankData.data[f1][i0L] + sfL*bankData.data[f1][i1L];
                rawL = (1-fFrac)*s0L + fFrac*s1L;
                if (fold > 0.001f) rawL = sinf(rawL * (1.0f + fold*3.5f));
                float phR = voices_[v].uniPhaseR;
                if (warp > 0.001f) phR = std::pow(phR, 1.0f + warp*2.5f);
                else if (warp < -0.001f) phR = 1.0f - std::pow(1.0f - phR, 1.0f + (-warp)*2.5f);
                phR = std::clamp(phR, 0.0f, 1.0f);
                float spR = phR * (float)strata::WavetableBank::kSamples;
                int i0R = ((int)spR) & 255; int i1R = (i0R+1)&255; float sfR = spR - std::floor(spR);
                float s0R = (1-sfR)*bankData.data[f0][i0R] + sfR*bankData.data[f0][i1R];
                float s1R = (1-sfR)*bankData.data[f1][i0R] + sfR*bankData.data[f1][i1R];
                rawR = (1-fFrac)*s0R + fFrac*s1R;
                if (fold > 0.001f) rawR = sinf(rawR * (1.0f + fold*3.5f));
            }
            float dryMix = 1.0f - 0.30f * unison;
            mixL_[i] += (s * dryMix + 0.30f * unison * rawL) * 0.22f * voices_[v].env;
            mixR_[i] += (s * dryMix + 0.30f * unison * rawR) * 0.22f * voices_[v].env;            voices_[v].phase += phaseInc;
            if (voices_[v].phase >= 1.0f) voices_[v].phase -= 1.0f;
            voices_[v].subPhase += subInc;
            if (voices_[v].subPhase >= 1.0f) voices_[v].subPhase -= 1.0f;
        }
    }
    // remove placeholder no-op line effect by not adding
    float cutoff = cutoffBase * (envMod != 0.0f ? std::pow(2.0f, envMod * maxEnv * 4.0f) : 1.0f);
    float cutoffTarget = std::clamp(cutoff, 20.0f, 0.42f * (float)sr_);
    float resoTarget = std::clamp(reso, 0.5f, 8.5f);
    const float coeff = 1.0f - std::exp(-1.0f / (0.005f * (float)sr_));
    for (int i = 0; i < frames; ++i) {
        volGainSmooth_ += (volTarget - volGainSmooth_) * volCoeff;
        cutoffSmooth_ += (cutoffTarget - cutoffSmooth_) * coeff;
        resoSmooth_ += (resoTarget - resoSmooth_) * coeff;
        if (!std::isfinite(cutoffSmooth_)) cutoffSmooth_ = cutoffTarget;
        if (!std::isfinite(resoSmooth_)) resoSmooth_ = resoTarget;
        if (!std::isfinite(svfIc1L_)) svfIc1L_ = 0.0f;
        if (!std::isfinite(svfIc2L_)) svfIc2L_ = 0.0f;
        if (!std::isfinite(svfIc1R_)) svfIc1R_ = 0.0f;
        if (!std::isfinite(svfIc2R_)) svfIc2R_ = 0.0f;
        float g = std::tan(3.14159265f * cutoffSmooth_ / (float)sr_);
        float k = 1.0f / resoSmooth_;
        float a1 = 1.0f / (1.0f + g * (g + k));
        float a2 = g * a1;
        float a3 = g * a2;
        // L
        float v3L = mixL_[i] - svfIc2L_;
        float v1 = a1 * svfIc1L_ + a2 * v3L;
        float v2 = svfIc2L_ + a2 * svfIc1L_ + a3 * v3L;
        svfIc1L_ = 2.0f * v1 - svfIc1L_;
        svfIc2L_ = 2.0f * v2 - svfIc2L_;
        float ssL = v2;
        // R
        float v3R = mixR_[i] - svfIc2R_;
        float v1r = a1 * svfIc1R_ + a2 * v3R;
        float v2r = svfIc2R_ + a2 * svfIc1R_ + a3 * v3R;
        svfIc1R_ = 2.0f * v1r - svfIc1R_;
        svfIc2R_ = 2.0f * v2r - svfIc2R_;
        float ssR = v2r;
        float resoComp = 1.0f / (1.0f + 0.16f * std::max(0.0f, resoSmooth_ - 0.7f));
        L[i] = ssL * volGainSmooth_ * resoComp;
        R[i] = ssR * volGainSmooth_ * resoComp;
    }
    // increment age
    for (auto& v : voices_) if (v.active) v.age += frames;
}

}  // namespace expander
