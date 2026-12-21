#include "MnmVoiceRunner.h"

#include <algorithm>
#include <cmath>

namespace expander {
namespace mnm {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNativeRate = 44100.0;
constexpr double kMiddleC = 25479004.0;
constexpr float kFullScale = 2147483648.0f;
}

void MnmVoiceRunner::prepare(double hostSampleRate) {
    sr_ = hostSampleRate;
    direct_ = (hostSampleRate == kNativeRate);
    phaseInc_ = kNativeRate / hostSampleRate;
    smoothK_ = static_cast<float>(1.0 - std::exp(-(1.0 / sr_) / 0.018));
    reset();
}

void MnmVoiceRunner::setMachine(int machineIdx) {
    ensureMachine(machineIdx);
}

void MnmVoiceRunner::reset() {
    heldCount_ = 0;
    env_ = 0.0f;
    envStage_ = 3;
    relStart_ = 0.0f;
    histInit_ = false;
    frac_ = 0.0;
    for (float& h : hist_) h = 0.0f;
    blockPos_ = opxy::block_frames;
    cutSmooth_ = cutoff_;
    resoSmooth_ = reso_;
    lpf_.setLowpass(sr_, cutSmooth_, resoSmooth_);
    lpf_.reset();
    if (machine_ >= 0) mnmReset(machine_, state_, common_, 1);
}

void MnmVoiceRunner::ensureMachine(int idx) {
    if (idx == machine_) return;
    machine_ = idx;
    for (int i = 0; i < 8; ++i) {
        const MnmMachineInfo& info = mnmMachineInfo(idx);
        slot_[i] = (i < info.slotCount) ? (info.defaults[i] << 24) : 0;
    }
    mnmReset(machine_, state_, common_, 1);
    blockPos_ = opxy::block_frames;
    histInit_ = false;
    frac_ = 0.0;
    for (float& h : hist_) h = 0.0f;
}

void MnmVoiceRunner::setSlot(int slot, int value127) {
    if (slot < 0 || slot >= 8) return;
    const int v = std::clamp(value127, 0, 127);
    slot_[slot] = (v == 127) ? 0x7fffffff : (v << 24);
    // TUNE fixed at center
    slot_[7] = 0x40000000;
}

void MnmVoiceRunner::setPageB(float atk, float dec, float sus, float rel, float cutoff, float reso, float glide, float volDb) {
    atk_ = std::max(0.001f, atk);
    dec_ = std::max(0.001f, dec);
    sus_ = std::clamp(sus, 0.0f, 1.0f);
    rel_ = std::max(0.001f, rel);
    cutoff_ = std::clamp(cutoff, 20.0f, std::min(18000.0f, 0.42f * static_cast<float>(sr_)));
    reso_ = std::clamp(reso, 0.5f, 8.5f);
    glide_ = std::clamp(glide, 0.0f, 0.5f);
    volDb_ = std::clamp(volDb, -60.0f, 0.0f);
    pageBDirty_ = true;
}

void MnmVoiceRunner::trigger(int machineIdx, int midiNote, float velocity, float velSens, float glide) {
    (void)glide;
    ensureMachine(machineIdx);
    if (machine_ < 0) return;
    // push note
    if (heldCount_ < 16) held_[heldCount_++] = midiNote;
    else { // drop oldest
        for (int i = 0; i < 15; ++i) held_[i] = held_[i+1];
        held_[15] = midiNote;
    }
    targetNote_ = midiNote;
    if (glide_ <= 0.001f || heldCount_ == 1) {
        currentNote_ = targetNote_;
        glidePos_ = 0.0f;
    }
    velGain_ = 1.0f - velSens + velSens * velocity;
    mnmTrigger(machine_, state_, common_);
    envStage_ = 0; // attack
    env_ = 0.0f;
    slot_[7] = 0x40000000;
}

void MnmVoiceRunner::noteOff(int midiNote) {
    // remove
    int idx = -1;
    for (int i = 0; i < heldCount_; ++i) if (held_[i] == midiNote) { idx = i; break; }
    if (idx >= 0) {
        for (int i = idx; i < heldCount_-1; ++i) held_[i] = held_[i+1];
        heldCount_--;
    }
    if (heldCount_ > 0) {
        targetNote_ = held_[heldCount_-1];
        if (glide_ <= 0.001f) currentNote_ = targetNote_;
    } else {
        envStage_ = 3; // release
        relStart_ = env_;
    }
}

void MnmVoiceRunner::renderBlock() {
    // update glide
    if (glide_ > 0.001f && currentNote_ != targetNote_) {
        float step = 1.0f / (glide_ * (float)sr_ / opxy::block_frames);
        if (step > 1.0f) step = 1.0f;
        glidePos_ += (targetNote_ - currentNote_) * step;
        if (std::fabs(glidePos_) >= std::fabs((float)(targetNote_ - currentNote_))) {
            currentNote_ = targetNote_;
            glidePos_ = 0.0f;
        }
    }
    int note = currentNote_ + (int)std::lround(glidePos_);
    const double p = kMiddleC * std::pow(2.0, (note - 60) / 12.0);
    const opxy::u32 inc = static_cast<opxy::u32>(p);
    for (opxy::u32& x : pitchBuf_) x = inc;
    slot_[7] = 0x40000000;
    mnmRender(machine_, state_, common_, blockBuf_, slot_, pitchBuf_);
    blockPos_ = 0;
}

float MnmVoiceRunner::next441() {
    if (blockPos_ >= static_cast<int>(opxy::block_frames)) renderBlock();
    const float s = static_cast<float>(blockBuf_[blockPos_++]) / kFullScale;
    return s * 1.0f;
}

float MnmVoiceRunner::resample() {
    if (!histInit_) {
        for (float& h : hist_) h = next441();
        histInit_ = true;
        frac_ = 0.0;
    }
    frac_ += phaseInc_;
    while (frac_ >= 1.0) {
        hist_[0] = hist_[1];
        hist_[1] = hist_[2];
        hist_[2] = hist_[3];
        hist_[3] = next441();
        frac_ -= 1.0;
    }
    const float p0 = hist_[0], p1 = hist_[1], p2 = hist_[2], p3 = hist_[3];
    const float t = static_cast<float>(frac_);
    const float t2 = t * t, t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

void MnmVoiceRunner::applyPageB(float& s) {
    if (pageBDirty_) {
        volGain_ = (volDb_ <= -59.9f) ? 0.0f : static_cast<float>(std::pow(10.0, volDb_ / 20.0));
        pageBDirty_ = false;
    }
    // Per-sample smoothed LPF (always in circuit): ~18 ms one-pole on
    // cutoff/reso, coeffs refreshed every sample so LFO sweeps are smooth.
    cutSmooth_ += (cutoff_ - cutSmooth_) * smoothK_;
    resoSmooth_ += (reso_ - resoSmooth_) * smoothK_;
    lpf_.setLowpass(sr_, cutSmooth_, resoSmooth_);
    s = static_cast<float>(lpf_.process(s));
}

void MnmVoiceRunner::process(float* L, float* R, int frames) {
    if (machine_ < 0) {
        for (int i = 0; i < frames; ++i) { L[i] = 0.0f; R[i] = 0.0f; }
        return;
    }
    // ADSR envelope per sample
    float atkStep = 1.0f / (atk_ * (float)sr_);
    float decStep = 1.0f / (dec_ * (float)sr_);
    float relStep = 1.0f / (rel_ * (float)sr_);
    for (int i = 0; i < frames; ++i) {
        // update env
        if (envStage_ == 0) {
            env_ += atkStep;
            if (env_ >= 1.0f) { env_ = 1.0f; envStage_ = 1; }
        } else if (envStage_ == 1) {
            env_ -= (1.0f - sus_) * decStep;
            if (env_ <= sus_) { env_ = sus_; envStage_ = 2; }
        } else if (envStage_ == 3) {
            env_ -= relStep * relStart_;
            if (env_ <= 0.0f) { env_ = 0.0f; }
        }
        float s = direct_ ? next441() : resample();
        if (heldCount_ == 0 && envStage_ != 3) { envStage_ = 3; relStart_ = env_; }
        if (heldCount_ == 0 && env_ <= 0.0001f) s = 0.0f;
        applyPageB(s);
        s *= velGain_ * env_ * volGain_;
        L[i] = s;
        R[i] = s;
    }
}

}  // namespace mnm
}  // namespace expander
