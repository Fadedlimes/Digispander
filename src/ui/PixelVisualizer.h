#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "AudioEngine.h"  // StereoFrame, VizNoteEvent (pure-C++ core, no JUCE)
#include "viz/VizModule.h"

namespace expander {

// Back-compat mode enum (maps to built-in ids).
enum class VizMode { Gol = 0, Dust, Scan, Cyma, Rain, Off, Count };

struct VizStageRect {
    int x, y, w, h;
};

// Pure-C++ visualizer host: owns the active VizModule, the rolling stereo
// history + analysis, and the auto-cycle random queue. Zero JUCE.
class PixelVisualizer {
public:
    PixelVisualizer();
    ~PixelVisualizer();

    bool setActiveId(const std::string& id);
    const std::string& activeId() const { return activeId_; }
    const char* activeName() const;
    void cycleMode(int delta = 1);

    void setAutoCycle(bool enabled) { autoCycle_ = enabled; }
    bool autoCycle() const { return autoCycle_; }
    void setCycleIntervalSec(int sec);
    int cycleIntervalSec() const { return cycleIntervalSec_; }

    void setQueueIds(std::vector<std::string> ids);
    const std::vector<std::string>& queueIds() const { return queueIds_; }
    bool isInQueue(const std::string& id) const;
    void toggleInQueue(const std::string& id);

    void triggerBurst();
    void reset();

    void pushAudio(const StereoFrame* frames, size_t count, double sampleRate);
    void pushNotes(const VizNoteEvent* events, size_t count);
    void step(float dtSeconds);
    void render(std::vector<bool>& fb, int fbW, int fbH, const VizStageRect& stage) const;

    // Back-compat helpers.
    void setMode(VizMode m);
    VizMode mode() const;

    // Read the analysis published by the last step() (0 when silent / not yet stepped).
    float lowE() const { return lowE_; }
    float midE() const { return midE_; }
    float highE() const { return highE_; }
    const std::array<float, 8>& bands() const { return bands_; }
    float centroid() const { return centroid_; }
    float dominantHz() const { return dominantHz_; }
    float rmsL() const { return rmsL_; }
    float rmsR() const { return rmsR_; }
    float peak() const { return peak_; }
    float transient() const { return transient_; }

private:
    VizAudioFrame makeFrame() const;

    std::array<StereoFrame, 1024> hist_;
    size_t histPos_ = 0;
    double sampleRate_ = 48000.0;
    float rmsL_ = 0.0f, rmsR_ = 0.0f, peak_ = 0.0f, transient_ = 0.0f;
    float slow_ = 0.0f;
    float lowE_ = 0.0f, midE_ = 0.0f, highE_ = 0.0f;
    // Smoothed 8-band spectrum + a single global spectral peak for [0..1]
    // normalization (per-band peaks would push silent bands to 1.0).
    std::array<float, 8> bandSmoothed_{};
    float spectrumPeak_ = 0.0f;
    // Latest FFT-derived analysis (published to VizAudioFrame each step).
    std::array<float, 8> bands_{};
    float centroid_ = 0.0f;
    float dominantHz_ = 0.0f;
    int lastNote_ = 60;
    uint32_t rng_ = 0x12345678u;

    std::unique_ptr<VizModule> activeViz_;
    std::string activeId_ = "gol";
    std::vector<std::string> queueIds_;
    bool autoCycle_ = false;
    int cycleIntervalSec_ = 15;
    float cycleTimer_ = 0.0f;
};

}  // namespace expander