#include "PlaitsModule.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ParameterMap.h"

namespace expander {

PlaitsModule::PlaitsModule() {
    scratch_.assign(16384 * kVoices, 0);
    stmlib::BufferAllocator allocator(scratch_.data(), scratch_.size());
    for (int i=0;i<kVoices;++i) {
        voices_[i].Init(&allocator);
    }
    // specs
    static const char* const kEngines[24] = {"VA VCF","PD","6OP FM1","6OP FM2","6OP FM3","TERRAIN","STR MCH","CHIPTUN","VA","WSHAPE","2OP FM","GRAIN","ADDITIV","WAVETBL","CHORD","SPEECH","SWARM","NOISE","PARTICL","STRING","MODAL","BASSDRM","SNARE","HIHAT"};
    specs_[0] = {"ENGINE",16,0.0,23.0,8.0,false,WidgetHint::Choice,kEngines,24};
    specs_[1] = {"HARM",17,0.0,1.0,0.5,false,WidgetHint::Dial,nullptr,0};
    specs_[2] = {"TIMBRE",18,0.0,1.0,0.5,false,WidgetHint::Dial,nullptr,0};
    specs_[3] = {"MORPH",19,0.0,1.0,0.5,false,WidgetHint::Dial,nullptr,0};
    specs_[4] = {"LPG DEC",20,0.0,1.0,0.5,false,WidgetHint::Dial,nullptr,0};
    specs_[5] = {"LPG CLR",21,0.0,1.0,0.5,false,WidgetHint::Dial,nullptr,0};
    specs_[6] = {"AUX MIX",22,0.0,1.0,0.0,false,WidgetHint::Dial,nullptr,0};
    specs_[7] = {"TUNE",23,-24.0,24.0,0.0,true,WidgetHint::Bipolar,nullptr,0};
    specs_[8] = {"ATK",78,0.001,2.0,0.001,false,WidgetHint::Envelope,nullptr,0};
    specs_[9] = {"DEC",79,0.01,4.0,1.5,false,WidgetHint::Envelope,nullptr,0};
    specs_[10]= {"SUS",80,0.0,1.0,1.0,false,WidgetHint::Envelope,nullptr,0};
    specs_[11]= {"REL",81,0.005,5.0,0.35,false,WidgetHint::Envelope,nullptr,0};
    specs_[12]= {"CUTOFF",82,20.0,18000.0,18000.0,false,WidgetHint::Filter,nullptr,0};
    specs_[13]= {"RESO",83,0.5,8.5,0.7,false,WidgetHint::Filter,nullptr,0};
    specs_[14]= {"MOD AMT",84,-1.0,1.0,0.0,true,WidgetHint::Bipolar,nullptr,0};
    specs_[15]= {"VOL",85,-60.0,0.0,-3.0,false,WidgetHint::Level,nullptr,0};
    for (int i=0;i<16;++i) norm_[i]=valueToNorm(specs_[i], specs_[i].def);
}

PlaitsModule::~PlaitsModule() = default;

void PlaitsModule::seedFilter() {
    cutSmooth_ = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
    resSmooth_ = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
    lpfL_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
    lpfR_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
    lpfL_.reset();
    lpfR_.reset();
}

void PlaitsModule::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    seedFilter();
    int sz = std::max(maxBlock, 4096);
    outBuf_.assign(static_cast<size_t>(sz), 0.0f);
    auxBuf_.assign(static_cast<size_t>(sz), 0.0f);
}

void PlaitsModule::setParam(int index, double norm) {
    if (index<0||index>=16) return;
    norm_[index]=std::clamp(norm,0.0,1.0);
}

void PlaitsModule::reset() {
    stmlib::BufferAllocator allocator(scratch_.data(), scratch_.size());
    for (int i=0;i<kVoices;++i) {
        allocator.Free();
        voices_[i].Init(&allocator);
    }
    for (int i=0;i<kVoices;++i) voiceActive_[i]=false;
    seedFilter();
}

void PlaitsModule::process(const MidiEvent* events, int n, const float*, const float*,
                          float* L, float* R, int frames) {
    if (frames <= 0) return;
    // allocate voices on note-on
    for (int i=0;i<n;++i) {
        if (events[i].type==MidiEvent::NoteOn && events[i].b>0) {
            int v = nextVoice_;
            nextVoice_ = (nextVoice_+1)%kVoices;
            voiceActive_[v]=true;
            voiceAge_[v]=0;
            note_ = events[i].a;
        }
    }
    // render in chunks into pre-allocated buffers (zero heap alloc in process)
    int bufCap = static_cast<int>(std::min(outBuf_.size(), auxBuf_.size()));
    if (bufCap <= 0) return;
    int offset = 0;
    while (offset < frames) {
        int chunk = std::min(frames - offset, bufCap);
        std::fill(outBuf_.begin(), outBuf_.begin() + chunk, 0.0f);
        std::fill(auxBuf_.begin(), auxBuf_.begin() + chunk, 0.0f);
        for (int v=0; v<kVoices; ++v) {
            if (!voiceActive_[v]) continue;
            plaits::Patch p;
            p.note = (float)note_ + (float)normToValue(specs_[7], norm_[7]);
            p.harmonics = static_cast<float>(norm_[1]);
            p.timbre = static_cast<float>(norm_[2]);
            p.morph = static_cast<float>(norm_[3]);
            p.frequency_modulation_amount = static_cast<float>(norm_[14]);
            p.timbre_modulation_amount = 0.0f;
            p.morph_modulation_amount = 0.0f;
            p.engine = (float)choiceIndex(24, norm_[0]);
            p.decay = static_cast<float>(norm_[4]);
            p.lpg_colour = static_cast<float>(norm_[5]);
            plaits::Modulations m;
            m.engine = 0.0f;
            m.note = 0.0f;
            m.frequency = 0.0f;
            m.harmonics = 0.0f;
            m.timbre = 0.0f;
            m.morph = 0.0f;
            m.trigger = (offset == 0 && voiceAge_[v] == 0) ? 1.0f : 0.0f;
            m.level = 1.0f;
            m.frequency_patched = false;
            m.timbre_patched = false;
            m.morph_patched = false;
            m.trigger_patched = true;
            m.level_patched = false;
            // render in 24-sample sub-chunks
            int pos = 0;
            while (pos < chunk) {
                int subChunk = std::min(24, chunk - pos);
                plaits::Voice::Frame frm[24];
                voices_[v].Render(p, m, frm, subChunk);
                m.trigger = 0.0f;
                for (int i=0;i<subChunk;++i) {
                    float s = frm[i].out / 32768.0f;
                    float aux = frm[i].aux / 32768.0f;
                    float mix = (1.0f-(float)norm_[6])*s + (float)norm_[6]*aux;
                    outBuf_[pos+i] += mix;
                    auxBuf_[pos+i] += mix;
                }
                pos += subChunk;
            }
        }
        // Page B CUTOFF/RESO: stereo Biquad LPF
        float vol = static_cast<float>(normToValue(specs_[15], norm_[15]));
        float volGain = (vol <= -59.9f) ? 0.0f : static_cast<float>(std::pow(10.0, vol/20.0));
        const double cutoffHz = std::clamp(20.0 * std::pow(900.0, norm_[12]), 20.0, 0.42 * sr_);
        const double reso = std::clamp(normToValue(specs_[13], norm_[13]), 0.5, 8.5);
        const double kSmooth = 1.0 - std::exp(-(1.0 / sr_) / 0.018);
        for (int i=0;i<chunk;++i) {
            cutSmooth_ += (cutoffHz - cutSmooth_) * kSmooth;
            resSmooth_ += (reso - resSmooth_) * kSmooth;
            lpfL_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
            lpfR_.setLowpass(sr_, static_cast<float>(cutSmooth_), static_cast<float>(resSmooth_));
            float s = lpfL_.process(outBuf_[static_cast<size_t>(i)] * volGain);
            float a = lpfR_.process(auxBuf_[static_cast<size_t>(i)] * volGain);
            L[offset + i] = s;
            R[offset + i] = a;
        }
        offset += chunk;
    }
    // increment voice age once per block for active voices
    for (int v=0; v<kVoices; ++v) {
        if (voiceActive_[v]) voiceAge_[v]++;
    }
}

}  // namespace expander
