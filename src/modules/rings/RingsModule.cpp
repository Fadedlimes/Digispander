#include "RingsModule.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>

#include "ParameterMap.h"

namespace expander {

namespace {
constexpr int kMaxBlock = rings::kMaxBlockSize;
}

RingsModule::RingsModule() {
    reverbBuffer_.assign(32768, 0);
    part_.Init(reverbBuffer_.data());
    // specs
    static const char* const kModels[6] = {"MODAL","SYMPATH","STRING","FM VOX","SYMP QN","STR+VRB"};
    static const char* const kPoly[3] = {"1 VOX","2 VOX","4 VOX"};
    std::vector<const char*> exc; exc.push_back("STRUM");
    for (int i=1;i<=16;++i) exc.push_back(nullptr); // placeholders
    static const char* excLabels[18];
    excLabels[0]="STRUM";
    static char buf[16][8];
    for (int i=1;i<=16;++i){ std::snprintf(buf[i-1],8,"TRK %d",i); excLabels[i]=buf[i-1]; }
    excLabels[17]="EXT";
    specs_[0] = {"MODEL",16,0.0,5.0,0.0,false,WidgetHint::Choice,kModels,6};
    specs_[1] = {"POLY",17,0.0,2.0,1.0,false,WidgetHint::Choice,kPoly,3};
    specs_[2] = {"STRUCT",18,0.0,1.0,0.5,false,WidgetHint::Dial,nullptr,0};
    specs_[3] = {"BRIGHT",19,0.0,1.0,0.5,false,WidgetHint::Dial,nullptr,0};
    specs_[4] = {"DAMP",20,0.0,1.0,0.7,false,WidgetHint::Dial,nullptr,0};
    specs_[5] = {"POS",21,0.0,1.0,0.5,false,WidgetHint::Dial,nullptr,0};
    specs_[6] = {"EXCITER",22,0.0,17.0,0.0,false,WidgetHint::Choice,excLabels,18};
    specs_[7] = {"TUNE",23,-24.0,24.0,0.0,true,WidgetHint::Bipolar,nullptr,0};
    specs_[8] = {"ATK",78,0.001,2.0,0.001,false,WidgetHint::Envelope,nullptr,0};
    specs_[9] = {"DEC",79,0.01,4.0,1.5,false,WidgetHint::Envelope,nullptr,0};
    specs_[10]= {"SUS",80,0.0,1.0,1.0,false,WidgetHint::Envelope,nullptr,0};
    specs_[11]= {"REL",81,0.005,5.0,2.5,false,WidgetHint::Envelope,nullptr,0};
    specs_[12]= {"CUTOFF",82,20.0,18000.0,18000.0,false,WidgetHint::Filter,nullptr,0};
    specs_[13]= {"RESO",83,0.5,8.5,0.7,false,WidgetHint::Filter,nullptr,0};
    specs_[14]= {"WIDTH",84,0.0,1.0,0.8,false,WidgetHint::Dial,nullptr,0};
    specs_[15]= {"VOL",85,-60.0,0.0,-2.0,false,WidgetHint::Level,nullptr,0};
    for (int i=0;i<16;++i) norm_[i]=valueToNorm(specs_[i], specs_[i].def);
    perf_.strum = false; perf_.internal_exciter = true; perf_.internal_strum = false;
    patch_.structure=0.5f; patch_.brightness=0.5f; patch_.damping=0.7f; patch_.position=0.5f;
}

void RingsModule::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    direct_ = (sampleRate == 48000.0);
    cutSmooth_ = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resSmooth_ = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
    lpf_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
    lpf_.reset();
    widthStereo_.prepare(sr_);
    int sz = std::max(maxBlock, 4096);
    inBuf_.assign(static_cast<size_t>(sz), 0.0f);
    outBuf_.assign(static_cast<size_t>(sz), 0.0f);
}

void RingsModule::setParam(int index, double norm) {
    if (index<0||index>=16) return;
    norm_[index]=std::clamp(norm,0.0,1.0);
    if (index==0) {
        int newModel = choiceIndex(6, norm_[0]);
        if (newModel != model_) {
            model_ = newModel;
            std::fill(reverbBuffer_.begin(), reverbBuffer_.end(), (uint16_t)0);
            part_.Init(reverbBuffer_.data());
            part_.set_model(static_cast<rings::ResonatorModel>(newModel));
            lpf_.reset();
        }
    }
    if (index==1) part_.set_polyphony(choiceIndex(3,norm_[1])==0?1:(choiceIndex(3,norm_[1])==1?2:4));
    if (index>=2 && index<=5) {
        patch_.structure = static_cast<float>(norm_[2]);
        patch_.brightness = static_cast<float>(norm_[3]);
        patch_.damping = static_cast<float>(norm_[4]);
        patch_.position = static_cast<float>(norm_[5]);
    }
    if (index==7) tonic_ = static_cast<int>(std::lround(normToValue(specs_[7], norm_[7]))) + 60;
    // page B
    atk_ = static_cast<float>(normToValue(specs_[8], norm_[8]));
    dec_ = static_cast<float>(normToValue(specs_[9], norm_[9]));
    sus_ = static_cast<float>(normToValue(specs_[10], norm_[10]));
    rel_ = static_cast<float>(normToValue(specs_[11], norm_[11]));
    width_ = static_cast<float>(norm_[14]);
    volGain_ = (normToValue(specs_[15], norm_[15]) <= -59.9) ? 0.0f : static_cast<float>(std::pow(10.0, normToValue(specs_[15], norm_[15])/20.0));
}

void RingsModule::reset() {
    part_.Init(reverbBuffer_.data());
    perf_ = rings::PerformanceState{};
    perf_.note = 0.0f;
    perf_.internal_strum = false;
    perf_.internal_exciter = true; perf_.internal_strum = false;
    env_ = 0.0f; envStage_ = 2;
    cutSmooth_ = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resSmooth_ = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
    lpf_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
    lpf_.reset();
    widthStereo_.reset();
}

int RingsModule::audioSourceTrack() const {
    int src = static_cast<int>(std::lround(normToValue(specs_[6], norm_[6])));
    if (src >= 1 && src <= 16) return src;
    return 0;
}

void RingsModule::process(const MidiEvent* events, int n, const float* inL, const float* inR,
                          float* L, float* R, int frames) {
    for (int i=0;i<n;++i) {
        if (events[i].type == MidiEvent::NoteOn && events[i].b > 0) {
            perf_.tonic = std::clamp((float)(events[i].a + (int)normToValue(specs_[7],norm_[7])), 0.0f, 127.0f);
            perf_.note = 0.0f;
            strumPending_ = true;
            if (envStage_ != 0) { envStage_ = 0; } // ramp attack from current env_
        } else if (events[i].type == MidiEvent::NoteOff) {
            envStage_ = 3; relStart_ = env_;
        }
    }
    processFrames(L, R, frames, inL, inR);
}

void RingsModule::processCtx(const ProcessContext& ctx, const MidiEvent* evts, int n,
                            float* L, float* R, int frames) {
    // handle events
    for (int i=0;i<n;++i) {
        if (evts[i].type == MidiEvent::NoteOn && evts[i].b > 0) {
            perf_.tonic = std::clamp((float)(evts[i].a + (int)normToValue(specs_[7],norm_[7])), 0.0f, 127.0f);
            perf_.note = 0.0f;
            strumPending_ = true;
            if (envStage_ != 0) { envStage_ = 0; } // ramp attack from current env_
        } else if (evts[i].type == MidiEvent::NoteOff) {
            envStage_ = 3; relStart_ = env_;
        }
    }
    int src = static_cast<int>(std::lround(normToValue(specs_[6], norm_[6])));
    perf_.internal_exciter = (src == 0);
    perf_.internal_strum = false;
    // process in chunks into pre-allocated buffers (zero heap alloc)
    int bufCap = static_cast<int>(std::min(inBuf_.size(), outBuf_.size()));
    if (bufCap <= 0) return;
    int offset = 0;
    while (offset < frames) {
        int chunk = std::min(frames - offset, bufCap);
        // fill inBuf_ with mono sum from source tracks or ext, or zero
        if (src >= 1 && src <= 16 && ctx.tracks) {
            const int t = src - 1;
            if (ctx.stereo) {
                for (int i=0;i<chunk;++i) inBuf_[i] = 0.5f*(ctx.tracks[2*t][offset+i] + ctx.tracks[2*t+1][offset+i]);
            } else {
                for (int i=0;i<chunk;++i) inBuf_[i] = ctx.tracks[t][offset+i];
            }
        } else if (src == 17) {
            if (ctx.extL && ctx.extR) {
                for (int i=0;i<chunk;++i) inBuf_[i] = 0.5f*(ctx.extL[offset+i] + ctx.extR[offset+i]);
            } else if (ctx.extL) {
                for (int i=0;i<chunk;++i) inBuf_[i] = ctx.extL[offset+i];
            } else if (ctx.extR) {
                for (int i=0;i<chunk;++i) inBuf_[i] = ctx.extR[offset+i];
            } else {
                std::fill(inBuf_.begin(), inBuf_.begin() + chunk, 0.0f);
            }
        } else {
            std::fill(inBuf_.begin(), inBuf_.begin() + chunk, 0.0f);
        }
        processFrames(L + offset, R + offset, chunk, nullptr, nullptr);
        offset += chunk;
    }
}

void RingsModule::processFrames(float* L, float* R, int frames, const float*, const float*) {
    int pos = 0;
    float atkStep = 1.0f / (std::max(0.001f,atk_)*(float)sr_);
    float decStep = 1.0f / (std::max(0.001f,dec_)*(float)sr_);
    float relStep = 1.0f / (std::max(0.001f,rel_)*(float)sr_);
    // Page B filter targets (per-sample smoothed below; always in circuit).
    const double cutoffHz = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    const double resoHz = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
    const double kSmooth = 1.0 - std::exp(-(1.0 / sr_) / 0.018);
    // slice into 24
    while (pos < frames) {
        int chunk = std::min(kMaxBlock, frames - pos);
        if (strumPending_) { perf_.strum = true; strumPending_ = false; }
        // excitation input chunk (from inBuf_, pre-filled by processCtx)
        float inChunk[kMaxBlock] = {};
        if (!perf_.internal_exciter) {
            for (int i=0;i<chunk;++i) inChunk[i] = inBuf_[pos+i];
        }
        float outChunk[24], auxChunk[24];
        part_.Process(perf_, patch_, inChunk, outChunk, auxChunk, chunk);
        perf_.strum = false;
        // blend + env
        for (int i=0;i<chunk;++i) {
            if (envStage_==0){ env_+=atkStep; if(env_>=1){env_=1;envStage_=1;} }
            else if (envStage_==1){ env_ -= (1-sus_)*decStep; if(env_<=sus_){env_=sus_;envStage_=2;} }
            else if (envStage_==3){ env_ -= relStep*relStart_; if(env_<=0) env_=0; }
            float s = (1.0f-width_)*0.5f*(outChunk[i]+auxChunk[i]) + width_*outChunk[i];
            if (perf_.internal_exciter) s *= env_;
            cutSmooth_ += (cutoffHz - cutSmooth_) * kSmooth;
            resSmooth_ += (resoHz - resSmooth_) * kSmooth;
            lpf_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
            s = lpf_.process(s);
            s *= volGain_;
            if (!std::isfinite(s)) { s = 0.0f; lpf_.reset(); }
            outBuf_[pos+i] = s;
        }
        pos += chunk;
    }
    // Apply stereo width via StereoWidener (Niemitalo quadrature).
    widthStereo_.process(outBuf_.data(), outBuf_.data(), L, R, frames, static_cast<float>(width_));
}

}  // namespace expander
