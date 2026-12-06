#include "PixelVisualizer.h"

#include <algorithm>
#include <cmath>

#include "viz/RegisterViz.h"
#include "viz/VizRegistry.h"

namespace expander {

namespace {
constexpr float kTwoPi = 6.28318530717958647692f;

const char* kModeIds[] = {"gol", "dust", "scan", "cyma", "rain", "off"};
}  // namespace

PixelVisualizer::PixelVisualizer() {
    registerBuiltInVisualizers();
    auto& reg = VizRegistry::instance();
    for (int i = 0; i < reg.count(); ++i)
        if (reg.entry(i).autoDefault) queueIds_.push_back(reg.entry(i).id);
    setActiveId("gol");
}

PixelVisualizer::~PixelVisualizer() = default;

bool PixelVisualizer::setActiveId(const std::string& id) {
    auto mod = VizRegistry::instance().create(id);
    if (!mod) return false;
    mod->reset();
    activeViz_ = std::move(mod);
    activeId_ = id;
    cycleTimer_ = 0.0f;
    return true;
}

const char* PixelVisualizer::activeName() const { return activeViz_ ? activeViz_->name() : "OFF"; }

void PixelVisualizer::cycleMode(int delta) {
    auto& reg = VizRegistry::instance();
    const int count = reg.count();
    if (count <= 0) return;
    int idx = reg.indexOfId(activeId_);
    if (idx < 0) idx = 0;
    idx = (idx + delta) % count;
    if (idx < 0) idx += count;
    setActiveId(reg.entry(idx).id);
}

void PixelVisualizer::setCycleIntervalSec(int sec) {
    const int opts[4] = {10, 15, 30, 60};
    int best = opts[0];
    for (int o : opts)
        if (std::abs(o - sec) < std::abs(best - sec)) best = o;
    cycleIntervalSec_ = best;
}

void PixelVisualizer::setQueueIds(std::vector<std::string> ids) { queueIds_ = std::move(ids); }

bool PixelVisualizer::isInQueue(const std::string& id) const {
    return std::find(queueIds_.begin(), queueIds_.end(), id) != queueIds_.end();
}

void PixelVisualizer::toggleInQueue(const std::string& id) {
    auto it = std::find(queueIds_.begin(), queueIds_.end(), id);
    if (it != queueIds_.end()) queueIds_.erase(it);
    else queueIds_.push_back(id);
}

void PixelVisualizer::triggerBurst() { if (activeViz_) activeViz_->triggerBurst(); }
void PixelVisualizer::reset() {
    if (activeViz_) activeViz_->reset();
    cycleTimer_ = 0.0f;
}

void PixelVisualizer::pushAudio(const StereoFrame* frames, size_t count, double sampleRate) {
    if (sampleRate > 0.0) sampleRate_ = sampleRate;
    if (frames == nullptr || count == 0) return;
    const double sr = (sampleRate_ > 0.0) ? sampleRate_ : 48000.0;
    const float aLow = static_cast<float>(1.0 - std::exp(-kTwoPi * 250.0 / sr));
    const float aHigh = static_cast<float>(1.0 - std::exp(-kTwoPi * 4000.0 / sr));
    double sumL = 0.0, sumR = 0.0;
    float pk = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        const StereoFrame f = frames[i];
        hist_[histPos_] = f;
        histPos_ = (histPos_ + 1) & 1023;
        sumL += static_cast<double>(f.l) * f.l;
        sumR += static_cast<double>(f.r) * f.r;
        pk = std::max(pk, std::max(std::fabs(f.l), std::fabs(f.r)));
        lpLowL_ += aLow * (f.l - lpLowL_);
        lpLowR_ += aLow * (f.r - lpLowR_);
        lpHighL_ += aHigh * (f.l - lpHighL_);
        lpHighR_ += aHigh * (f.r - lpHighR_);
    }
    const float inv = 1.0f / static_cast<float>(count);
    const float blockL = static_cast<float>(std::sqrt(sumL * inv));
    const float blockR = static_cast<float>(std::sqrt(sumR * inv));
    rmsL_ = 0.9f * rmsL_ + 0.1f * blockL;
    rmsR_ = 0.9f * rmsR_ + 0.1f * blockR;
    peak_ = std::max(peak_ * 0.9f, pk);
    const float energy = 0.5f * (rmsL_ + rmsR_);
    slow_ = 0.95f * slow_ + 0.05f * energy;
    transient_ = std::max(0.0f, energy - slow_);
    const float lowAbs = 0.5f * (std::fabs(lpLowL_) + std::fabs(lpLowR_));
    const float highAbs = 0.5f * (std::fabs(frames[count - 1].l - lpHighL_) +
                                  std::fabs(frames[count - 1].r - lpHighR_));
    lowE_ = 0.85f * lowE_ + 0.15f * lowAbs;
    highE_ = 0.85f * highE_ + 0.15f * highAbs;
    midE_ = std::max(0.0f, energy - lowE_ - highE_);
}

void PixelVisualizer::pushNotes(const VizNoteEvent* events, size_t count) {
    if (activeViz_ && events != nullptr) activeViz_->onNotes(events, count);
}

VizAudioFrame PixelVisualizer::makeFrame() const {
    VizAudioFrame f;
    f.rmsL = rmsL_;
    f.rmsR = rmsR_;
    f.peak = peak_;
    f.transient = transient_;
    f.lowE = lowE_;
    f.midE = midE_;
    f.highE = highE_;
    f.history = hist_.data();
    f.historyCount = 1024;
    f.historyHead = histPos_;
    f.sampleRate = sampleRate_;
    return f;
}

void PixelVisualizer::step(float dtSeconds) {
    const float dt = (dtSeconds > 0.0f && dtSeconds < 0.5f) ? dtSeconds : (1.0f / 30.0f);
    transient_ *= 0.85f;
    if (activeViz_) activeViz_->step(makeFrame(), dt);
    if (autoCycle_ && !queueIds_.empty()) {
        cycleTimer_ += dt;
        if (cycleTimer_ >= static_cast<float>(cycleIntervalSec_)) {
            cycleTimer_ = 0.0f;
            std::string pick = queueIds_[static_cast<size_t>(rng_ % queueIds_.size())];
            rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
            if (queueIds_.size() >= 2 && pick == activeId_) {
                // avoid immediate repeat
                pick = queueIds_[static_cast<size_t>(rng_ % queueIds_.size())];
                rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
            }
            setActiveId(pick);
        }
    }
}

void PixelVisualizer::render(std::vector<bool>& fb, int fbW, int fbH,
                             const VizStageRect& stage) const {
    if (!activeViz_) return;
    VizCanvas canvas(fb, fbW, fbH, stage.x, stage.y, stage.w, stage.h);
    activeViz_->render(canvas);
}

void PixelVisualizer::setMode(VizMode m) {
    int idx = static_cast<int>(m);
    if (idx < 0 || idx >= 6) idx = 0;
    setActiveId(kModeIds[idx]);
}

VizMode PixelVisualizer::mode() const {
    for (int i = 0; i < 6; ++i)
        if (activeId_ == kModeIds[i]) return static_cast<VizMode>(i);
    return VizMode::Gol;
}

}  // namespace expander