#include "GranularModule.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif



#include <algorithm>
#include <cmath>

#include "ParameterMap.h"

namespace expander {

GranularModule::GranularModule() {
    specs_ = {{
        {"SRC",      16, 0.0, 17.0, 0.0, false, WidgetHint::Choice},
        {"FREEZE",   17, 0.0, 2.0, 0.0, false, WidgetHint::Choice},
        {"GRAIN SZ", 18, 5.0, 200.0, 110.0, false, WidgetHint::Envelope},
        {"DENSITY",  19, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"POSITION", 20, 0.0, 1.0, 0.3, false, WidgetHint::Dial},
        {"SPRAY",    21, 0.0, 1.0, 0.35, false, WidgetHint::Dial},
        {"CUTOFF",   22, 20.0, 18000.0, 10000.0, false, WidgetHint::Filter},
        {"RESO",     23, 0.5, 8.5, 1.5, false, WidgetHint::Filter},
        // Page B slots 0..3 = ATK -> DEC -> SUS -> REL (CC 78..81), VOL in slot 7 (CC 85).
        {"ATK",      24, 0.5, 500.0, 8.0, false, WidgetHint::Envelope},
        {"DEC",      25, 5.0, 2000.0, 500.0, false, WidgetHint::Envelope},
        {"SUS",      26, 0.0, 100.0, 80.0, false, WidgetHint::Envelope},
        {"REL",      27, 5.0, 3000.0, 300.0, false, WidgetHint::Envelope},
        {"PITCH",    28, -12.0, 12.0, 0.0, true, WidgetHint::Bipolar},
        {"SPREAD",   29, 0.0, 1.0, 0.5, false, WidgetHint::Dial},
        {"FEEDBACK", 30, 0.0, 0.9, 0.2, false, WidgetHint::Dial},
        {"VOL",      31, -60.0, 0.0, -3.1, false, WidgetHint::Level},
    }};
    for (int i = 0; i < 16; ++i)
        norm_[static_cast<size_t>(i)] = valueToNorm(specs_[static_cast<size_t>(i)], specs_[static_cast<size_t>(i)].def);
    src_ = 0; mode_ = 0; frozen_ = false;
}

void GranularModule::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    (void)maxBlock;
    const int N = static_cast<int>(2.0 * sr_);
    internal_.assign(static_cast<size_t>(N), 0.0f);
    const double f = 110.0;
    for (int i = 0; i < N; ++i) {
        const double t = static_cast<double>(i) / sr_;
        const double saw = 2.0 * (t * f - std::floor(t * f)) - 1.0;
        const double sqr = ((t * f) < 0.5) ? 0.6 : -0.6;
        const double fifth = 0.4 * std::sin(2.0 * M_PI * t * f * (1.5 + 0.5 * std::sin(2.0 * M_PI * t * 0.25)));
        const double harm = 0.25 * std::sin(2.0 * M_PI * t * f * 4.0) * (0.5 + 0.5 * std::sin(2.0 * M_PI * t * 0.5));
        internal_[static_cast<size_t>(i)] = static_cast<float>((saw + sqr + fifth + harm) / 3.5);
    }
    ringL_.assign(static_cast<size_t>(N), 0.0f);
    ringR_.assign(static_cast<size_t>(N), 0.0f);
    frozenL_.assign(static_cast<size_t>(N), 0.0f);
    frozenR_.assign(static_cast<size_t>(N), 0.0f);
    write_ = 0; spawnAccum_ = 0.0; spawnPhase_ = 1.0; spawnCount_ = 0;
    for (auto& g : grains_) g.active = false;
    cutSmooth_ = std::clamp(20.0 * std::pow(900.0, norm_[6]), 20.0, 0.42 * sr_);
    resSmooth_ = std::clamp(normToValue(specs_[7], norm_[7]), 0.5, 8.5);
    lpL_.setLowpass(sr_, cutSmooth_, resSmooth_); lpR_.setLowpass(sr_, cutSmooth_, resSmooth_);
    lpL_.reset(); lpR_.reset();
}

void GranularModule::setParam(int index, double norm) {
    if (index < 0 || index >= 16) return;
    norm_[static_cast<size_t>(index)] = std::clamp(norm, 0.0, 1.0);
    if (index == 0) src_ = choiceQuantize("SRC", norm_[0]);
    if (index == 1) {
        mode_ = choiceQuantize("FREEZE", norm_[1]);
        if (mode_ == 2 && !frozen_) {
            frozenL_ = (write_ > 0) ? ringL_ : internal_;
            frozenR_ = (write_ > 0) ? ringR_ : internal_;
            frozen_ = true;
        } else if (mode_ != 2) frozen_ = false;
    }
}

double GranularModule::readRing(const std::vector<float>& ring, double pos) const {
    const int N = static_cast<int>(ring.size());
    if (N <= 0) return 0.0;
    pos = std::fmod(pos + N, N);
    const int idx = static_cast<int>(pos) % N;
    const double frac = pos - std::floor(pos);
    const double a = ring[static_cast<size_t>(idx)];
    const double b = ring[static_cast<size_t>((idx + 1) % N)];
    return a + (b - a) * frac;  // linear interpolation
}

void GranularModule::spawnGrain(double basePos, double pitch, double pan) {
    for (auto& g : grains_) {
        if (!g.active) {
            g.active = true; g.pos = basePos; g.inc = pitch; g.age = 0.0;
            g.len = std::max(1.0, normToValue(specs_[2], norm_[2]) * 0.001 * sr_);
            g.pan = std::clamp(pan, -1.0, 1.0);
            g.amp = 0.0;
            return;
        }
    }
}

void GranularModule::process(const MidiEvent* evts, int n,
                             const float* inL, const float* inR,
                             float* L, float* R, int frames) {
    float* trk[2] = {const_cast<float*>(inL), const_cast<float*>(inR)};
    ProcessContext ctx; ctx.tracks = trk; ctx.numTracks = 1; ctx.stereo = true;
    processCtx(ctx, evts, n, L, R, frames);
}

void GranularModule::processCtx(const ProcessContext& ctx, const MidiEvent* evts, int n,
                                float* L, float* R, int frames) {
    const double pos = norm_[4];
    const double density = 2.0 + norm_[3] * 33.0;  // 2..35 grains/sec
    const double spray = norm_[5];
    const double cutoff = 20.0 * std::pow(900.0, norm_[6]);
    const double reso = normToValue(specs_[7], norm_[7]);
    const double resoComp = 1.0 / (1.0 + 0.18 * std::max(0.0, reso - 1.0));
    const double pitch = std::pow(2.0, normToValue(specs_[12], norm_[12]) / 12.0);  // PITCH only
    const double spread = norm_[13];
    const double vol = std::pow(10.0, normToValue(specs_[15], norm_[15]) / 20.0) * resoComp;
    const double dt = 1.0 / sr_;
    const bool thru = (mode_ == 1);
    const int RN = static_cast<int>(ringL_.size());
    const double grainSamples = std::max(1.0, normToValue(specs_[2], norm_[2]) * 0.001 * sr_);

    // Raw source for recording
    const float* rawL = internal_.data();
    const float* rawR = internal_.data();
    const bool useInternal = (src_ == 0);
    if (!useInternal && src_ != 17 && ctx.tracks != nullptr) {
        const int t = src_ - 1;
        if (ctx.stereo) { rawL = ctx.tracks[2*t]; rawR = ctx.tracks[2*t+1]; }
        else { rawL = ctx.tracks[t]; rawR = ctx.tracks[t]; }
    } else if (src_ == 17) { rawL = ctx.extL; rawR = ctx.extR; }

    const bool useFrozen = frozen_ && (mode_ == 2);
    const std::vector<float>& playL = useFrozen ? frozenL_ : ringL_;
    const std::vector<float>& playR = useFrozen ? frozenR_ : ringR_;

    // Read offset across the full buffer: 0 = newest (behind write), 1 = oldest.
    const double maxDelay = std::max(1.0, RN - grainSamples - 512.0);
    const double baseDelay = pos * maxDelay;
    const double spraySamples = spray * 0.5 * RN;

    auto spawn = [&](double extraJitter) {
        double lo = grainSamples * std::max(1.0, pitch) + 512.0;
        double hi = maxDelay;
        if (lo > hi) lo = hi;
        double delay = std::clamp(baseDelay + extraJitter, lo, hi);
        if (!useFrozen) delay = std::min(delay, static_cast<double>(write_));  // never read before start
        const double base = useFrozen ? 0.0 : std::fmod(write_ - delay + static_cast<double>(RN), static_cast<double>(RN));
        const double pan = (spawnCount_ == 0) ? 0.0 : ((spawnCount_ & 1) ? spread : -spread);
        spawnGrain(base, pitch, pan);
        ++spawnCount_;
    };

    for (int e = 0; e < n; ++e) {
        if (evts[e].type == MidiEvent::NoteOn && evts[e].b > 0 && !thru) {
            const double jit = (spray > 0.0) ? std::sin((e + 1) * 12.9898) * spraySamples : 0.0;
            spawn(jit);
        }
    }

    // THRU: continuous spawn handled per-sample below

    // Cutoff/reso targets are smoothed per-sample in the loop below (~18 ms).
    const double cutTarget = std::clamp(cutoff, 20.0, 0.42 * sr_);
    const double resTarget = std::clamp(reso, 0.5, 8.5);
    const double kSmooth = 1.0 - std::exp(-dt / 0.018);

    const double atk = normToValue(specs_[8], norm_[8]);
    const double dec = normToValue(specs_[9], norm_[9]);
    const double sus = norm_[10];
    const double rel = normToValue(specs_[11], norm_[11]);
    const double fb = std::min(0.85, normToValue(specs_[14], norm_[14]));

    float inPk = 0.0f, bufPk = 0.0f, outPk = 0.0f;
    const double gain = 0.35;
    for (int i = 0; i < frames; ++i) {
        // THRU per-sample spawn accumulator (1.5..35 grains/sec)
        if (thru) {
            spawnPhase_ += density / sr_;
            while (spawnPhase_ >= 1.0) {
                spawnPhase_ -= 1.0;
                const double jit = (spray > 0.0) ? std::sin((write_ + i) * 12.9898) * spraySamples : 0.0;
                spawn(jit);
            }
        }
        // Record into the ring every sample with safe feedback
        if (!useFrozen) {
            const double inL = rawL != nullptr ? rawL[i] : 0.0;
            const double inR = rawR != nullptr ? rawR[i] : 0.0;
            ringL_[static_cast<size_t>(write_)] = static_cast<float>(inL + fb * ringL_[static_cast<size_t>(write_)]);
            ringR_[static_cast<size_t>(write_)] = static_cast<float>(inR + fb * ringR_[static_cast<size_t>(write_)]);
            write_ = (write_ + 1) % RN;
            inPk = std::max(inPk, static_cast<float>(std::fabs(inL)));
        }

        double l = 0.0, r = 0.0;
        for (auto& g : grains_) {
            if (!g.active) continue;
            // grain amp ADSR
            const double ca = 1.0 - std::exp(-dt / (0.001 * atk));
            const double cd = 1.0 - std::exp(-dt / (0.001 * dec));
            const double cr = 1.0 - std::exp(-dt / (0.001 * rel));
            if (g.age < g.len * 0.2) g.amp += (1.0 - g.amp) * ca;
            else g.amp += (sus - g.amp) * cd;
            if (g.age > g.len * 0.8) g.amp += (0.0 - g.amp) * cr;
            const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * (g.age / g.len));
            const double gp = g.pos + g.age * g.inc;
            const double sL = readRing(playL, gp);
            const double sR = readRing(playR, gp);
            const double gl = std::sqrt(0.5 * (1.0 - g.pan));
            const double gr = std::sqrt(0.5 * (1.0 + g.pan));
            l += sL * w * gl * g.amp;
            r += sR * w * gr * g.amp;
            bufPk = std::max(bufPk, static_cast<float>(std::fabs(sL)));
            g.age += 1.0;
            if (g.age >= g.len) g.active = false;
        }
        cutSmooth_ += (cutTarget - cutSmooth_) * kSmooth;
        resSmooth_ += (resTarget - resSmooth_) * kSmooth;
        lpL_.setLowpass(sr_, cutSmooth_, resSmooth_);
        lpR_.setLowpass(sr_, cutSmooth_, resSmooth_);
        l = lpL_.process(l * gain) * vol;
        r = lpR_.process(r * gain) * vol;
        L[i] = static_cast<float>(l);
        R[i] = static_cast<float>(r);
        outPk = std::max(outPk, static_cast<float>(std::fabs(l)));
    }
    inPeak_.store(inPk, std::memory_order_relaxed);
    bufPeak_.store(bufPk, std::memory_order_relaxed);
    outPeak_.store(outPk, std::memory_order_relaxed);
}

int GranularModule::activeGrains() const {
    int n = 0; for (const auto& g : grains_) if (g.active) ++n; return n;
}

void GranularModule::reset() {
    for (auto& g : grains_) g.active = false;
    std::fill(ringL_.begin(), ringL_.end(), 0.0f);
    std::fill(ringR_.begin(), ringR_.end(), 0.0f);
    write_ = 0; spawnAccum_ = 0.0; spawnCount_ = 0; frozen_ = false;
    cutSmooth_ = std::clamp(20.0 * std::pow(900.0, norm_[6]), 20.0, 0.42 * sr_);
    resSmooth_ = std::clamp(normToValue(specs_[7], norm_[7]), 0.5, 8.5);
    lpL_.setLowpass(sr_, cutSmooth_, resSmooth_); lpR_.setLowpass(sr_, cutSmooth_, resSmooth_);
    lpL_.reset(); lpR_.reset();
}

}  // namespace expander