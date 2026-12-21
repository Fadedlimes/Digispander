#include "MdVoiceRunner.h"

#include <algorithm>
#include <cmath>

namespace expander {
namespace md {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNativeRate = 44100.0;
constexpr double kMiddleC = 25479004.0;   // opxy::Pitch for middle C at 44.1 kHz
constexpr float kFullScale = 2147483648.0f;  // 2^31
}  // namespace

void MdVoiceRunner::prepare(double hostSampleRate) {
    sr_ = hostSampleRate;
    direct_ = (hostSampleRate == kNativeRate);
    phaseInc_ = kNativeRate / hostSampleRate;
    reset();
}

void MdVoiceRunner::setFamily(MdFamily family) {
    if (family == family_) return;
    family_ = family;
    machine_ = -1;
    common_ = ::md::Common{};
    blockPos_ = opxy::block_frames;
    histInit_ = false;
    frac_ = 0.0;
    for (float& h : hist_) h = 0.0f;
}

void MdVoiceRunner::setMachine(int machineIdx) {
    ensureMachine(machineIdx);
}

void MdVoiceRunner::reset() {
    common_ = ::md::Common{};
    blockPos_ = opxy::block_frames;
    histInit_ = false;
    frac_ = 0.0;
    for (float& h : hist_) h = 0.0f;
    held_ = 0.0f;
    srrPhase_ = 0.0;
    hpf_.reset();
    lpf_.reset();
    pageBDirty_ = true;
    if (machine_ >= 0) mdReset(family_, machine_, state_, common_, 1);
}

void MdVoiceRunner::ensureMachine(int idx) {
    if (idx == machine_) return;
    machine_ = idx;
    const MdMachineInfo& info = mdMachineInfo(family_, idx);
    level_ = info.level;
    for (int i = 0; i < 8; ++i)
        slot_[i] = (i < info.slotCount && info.defaults) ? (info.defaults[i] << 24) : 0;
    mdReset(family_, idx, state_, common_, 1);
    blockPos_ = opxy::block_frames;
    histInit_ = false;
    frac_ = 0.0;
    for (float& h : hist_) h = 0.0f;
}

void MdVoiceRunner::setSlot(int slot, int value127) {
    if (slot < 0 || slot >= 8) return;
    const int v = std::clamp(value127, 0, 127);
    slot_[slot] = (v == 127) ? 0x7fffffff : (v << 24);
}

void MdVoiceRunner::setPageB(float hpfHz, float lpfHz, float srr, float pan, float volDb) {
    hpfHz_ = hpfHz;
    lpfHz_ = lpfHz;
    srr_ = std::clamp(srr, 0.0f, 1.0f);
    pan_ = std::clamp(pan, -1.0f, 1.0f);
    volDb_ = std::clamp(volDb, -60.0f, 0.0f);
    pageBDirty_ = true;
}

void MdVoiceRunner::trigger(int machineIdx, int midiNote, float velocity, float velSens) {
    ensureMachine(machineIdx);
    if (machine_ < 0) return;
    const double p = kMiddleC * std::pow(2.0, (midiNote - 60) / 12.0);
    const opxy::u32 inc = static_cast<opxy::u32>(p);
    for (opxy::u32& x : pitchBuf_) x = inc;
    velGain_ = 1.0f - velSens + velSens * velocity;
    mdTrigger(family_, machine_, state_, common_);
}

void MdVoiceRunner::renderBlock() {
    mdRender(family_, machine_, state_, common_, blockBuf_, slot_, pitchBuf_);
    blockPos_ = 0;
}

float MdVoiceRunner::next441() {
    if (blockPos_ >= static_cast<int>(opxy::block_frames)) renderBlock();
    const float s = static_cast<float>(blockBuf_[blockPos_++]) / kFullScale;
    return s * level_;
}

float MdVoiceRunner::resample() {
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

void MdVoiceRunner::applyPageB(float& s) {
    if (pageBDirty_) {
        hpfOn_ = hpfHz_ > 22.0f;
        lpfOn_ = lpfHz_ < 19500.0f;
        if (hpfOn_) hpf_.setHighpass(sr_, hpfHz_, 0.707);
        if (lpfOn_) lpf_.setLowpass(sr_, lpfHz_, 0.707);
        srrHold_ = 1 + static_cast<int>(srr_ * 7.0f);
        const double a = (pan_ + 1.0) * kPi * 0.25;
        gl_ = static_cast<float>(std::cos(a));
        gr_ = static_cast<float>(std::sin(a));
        volGain_ = (volDb_ <= -59.9f) ? 0.0f : static_cast<float>(std::pow(10.0, volDb_ / 20.0));
        pageBDirty_ = false;
    }
    if (srrHold_ > 1) {
        srrPhase_ += 1.0;
        if (srrPhase_ >= srrHold_) { srrPhase_ = 0.0; held_ = s; }
        s = held_;
    }
    if (drive_ > 0.0001f) {
        const float g = 1.0f + drive_ * 8.0f;
        s = std::tanh(s * g) / std::tanh(g);
    }
    if (hpfOn_) s = static_cast<float>(hpf_.process(s));
    if (lpfOn_) s = static_cast<float>(lpf_.process(s));
}

void MdVoiceRunner::process(float* L, float* R, int frames) {
    if (machine_ < 0) {
        for (int i = 0; i < frames; ++i) { L[i] = 0.0f; R[i] = 0.0f; }
        return;
    }
    for (int i = 0; i < frames; ++i) {
        float s = direct_ ? next441() : resample();
        applyPageB(s);
        s *= velGain_;
        L[i] = s * gl_ * volGain_;
        R[i] = s * gr_ * volGain_;
    }
}

}  // namespace md
}  // namespace expander