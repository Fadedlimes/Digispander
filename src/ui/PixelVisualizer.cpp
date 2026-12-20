#include "PixelVisualizer.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "viz/RegisterViz.h"
#include "viz/VizRegistry.h"

namespace expander {

namespace {
constexpr float kTwoPi = 6.28318530717958647692f;

const char* kModeIds[] = {"gol", "dust", "scan", "cyma", "rain", "off"};

// In-place iterative Radix-2 FFT, decimation-in-time. n must be a power of 2.
// Zero heap, stack-friendly (complex<float>[1024] == 8 KB).
void fftInPlace(std::complex<float>* x, int n) {
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        const float ang = -kTwoPi / static_cast<float>(len);
        const std::complex<float> wlen(std::cos(ang), std::sin(ang));
        const int half = len >> 1;
        for (int i = 0; i < n; i += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (int j = 0; j < half; ++j) {
                const std::complex<float> u = x[i + j];
                const std::complex<float> v = x[i + j + half] * w;
                x[i + j] = u + v;
                x[i + j + half] = u - v;
                w *= wlen;
            }
        }
    }
}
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
    double sumL = 0.0, sumR = 0.0;
    float pk = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        const StereoFrame f = frames[i];
        hist_[histPos_] = f;
        histPos_ = (histPos_ + 1) & 1023;
        sumL += static_cast<double>(f.l) * f.l;
        sumR += static_cast<double>(f.r) * f.r;
        pk = std::max(pk, std::max(std::fabs(f.l), std::fabs(f.r)));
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
    f.bands = bands_;
    f.centroid = centroid_;
    f.dominantHz = dominantHz_;
    f.history = hist_.data();
    f.historyCount = 1024;
    f.historyHead = histPos_;
    f.sampleRate = sampleRate_;
    return f;
}

void PixelVisualizer::step(float dtSeconds) {
    const float dt = (dtSeconds > 0.0f && dtSeconds < 0.5f) ? dtSeconds : (1.0f / 30.0f);
    transient_ *= 0.85f;

    // ---- 1024-pt Radix-2 FFT over the latest mono history (zero heap) ----
    constexpr int kFftN = 1024;
    constexpr int kNyquist = kFftN / 2;
    const double sr = (sampleRate_ > 0.0) ? sampleRate_ : 48000.0;
    std::complex<float> spec[kFftN];
    for (int i = 0; i < kFftN; ++i) spec[i] = std::complex<float>(0.0f, 0.0f);
    float monoSumSq = 0.0f;
    for (int i = 0; i < kFftN; ++i) {
        const StereoFrame f = hist_[static_cast<size_t>((histPos_ + i) & 1023)];
        const float m = 0.5f * (f.l + f.r);
        const float hann = 0.5f * (1.0f - std::cos(kTwoPi * static_cast<float>(i) /
                                                        static_cast<float>(kFftN - 1)));
        spec[i] = std::complex<float>(m * hann, 0.0f);
        monoSumSq += m * m;
    }
    const float monoRms = std::sqrt(monoSumSq / static_cast<float>(kFftN));
    fftInPlace(spec, kFftN);

    // Magnitude spectrum for bins 0..Nyquist.
    float mag[kNyquist + 1];
    float magSum = 0.0f;
    float weightedSum = 0.0f;
    int peakBin = 0;
    float peakMag = 0.0f;
    for (int k = 0; k <= kNyquist; ++k) {
        const float re = spec[k].real();
        const float im = spec[k].imag();
        const float m = std::sqrt(re * re + im * im);
        mag[k] = m;
        magSum += m;
        weightedSum += static_cast<float>(k) * m;
        if (m > peakMag) { peakMag = m; peakBin = k; }
    }

    // 8 log-spaced perceptual bands: ~20-60, 60-150, 150-350, 350-800,
    // 800-1.8k, 1.8k-4k, 4k-9k, 9k-20k Hz.
    static const float kEdges[9] = {20.0f, 60.0f, 150.0f, 350.0f, 800.0f, 1800.0f, 4000.0f, 9000.0f, 20000.0f};
    auto freqToBin = [&](float f) {
        return std::clamp(static_cast<int>(std::floor(f * static_cast<float>(kFftN) / static_cast<float>(sr) + 0.5f)),
                          0, kNyquist);
    };
    // Pass 1: smooth each band power.
    for (int b = 0; b < 8; ++b) {
        const int lo = freqToBin(kEdges[b]);
        const int hi = std::min(freqToBin(kEdges[b + 1]), kNyquist);
        float bandPower = 0.0f;
        for (int k = lo; k <= hi; ++k) bandPower += mag[k];
        bandSmoothed_[static_cast<size_t>(b)] =
            0.7f * bandSmoothed_[static_cast<size_t>(b)] + 0.3f * bandPower;
    }
    // Global spectral peak (max over bands and over time) for [0..1] normalization.
    float thisStepMax = 0.0f;
    for (int b = 0; b < 8; ++b)
        if (bandSmoothed_[static_cast<size_t>(b)] > thisStepMax) thisStepMax = bandSmoothed_[static_cast<size_t>(b)];
    if (thisStepMax > spectrumPeak_) spectrumPeak_ = thisStepMax;
    // Pass 2: normalize by the global peak.
    for (int b = 0; b < 8; ++b) {
        float val = bandSmoothed_[static_cast<size_t>(b)] / (spectrumPeak_ + 1e-6f);
        bands_[static_cast<size_t>(b)] = std::clamp(val, 0.0f, 1.0f);
    }

    // Legacy low/mid/high derived from bands (< 250 Hz / 250-4 kHz / > 4 kHz).
    lowE_ = bands_[0] + bands_[1];
    midE_ = bands_[2] + bands_[3] + bands_[4] + bands_[5];
    highE_ = bands_[6] + bands_[7];
    if (lowE_ > 1.0f) lowE_ = 1.0f;
    if (midE_ > 1.0f) midE_ = 1.0f;
    if (highE_ > 1.0f) highE_ = 1.0f;

    // Log-normalized spectral centroid [0..1].
    if (magSum > 1e-6f) {
        const float cHz = (weightedSum / magSum) * static_cast<float>(sr) / static_cast<float>(kFftN);
        centroid_ = std::clamp(std::log10(cHz / 20.0f) / std::log10(20000.0f / 20.0f), 0.0f, 1.0f);
    } else {
        centroid_ = 0.0f;
    }

    // Dominant frequency (Hz), gated by RMS noise floor.
    if (monoRms > 1e-4f)
        dominantHz_ = static_cast<float>(peakBin) * static_cast<float>(sr) / static_cast<float>(kFftN);
    else
        dominantHz_ = 0.0f;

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