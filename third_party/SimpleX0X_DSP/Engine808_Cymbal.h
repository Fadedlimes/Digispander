#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include "DspUtils.h"

namespace SimpleX0X
{

/**
 * @class Engine808_Cymbal
 * @brief Physically-modeled circuit of the Roland TR-808 Cymbal (CY).
 *
 * Hardware Circuit Emulation:
 * - 6-Schmitt-Trigger Inharmonic Core: Exact SPICE-measured frequencies:
 *   800.0 Hz, 540.0 Hz, 522.7 Hz, 369.6 Hz, 304.4 Hz, 205.3 Hz.
 * - Dual Parallel Filter Network:
 *     * BPF 1 (High Sizzle): 7100 Hz active bandpass into highpass filter.
 *     * BPF 2 (Gong / Body): 3440 Hz active bandpass into highpass filter.
 * - Hardware Asymmetric Envelopes: The high sizzle has a fixed fast splash decay (~180ms),
 *   while the lower 3440 Hz body is modulated by the DECAY knob (350ms - 1400ms).
 * - Tone Control: Crossfades the 3440 Hz body against the 7100 Hz shimmer.
 * - ALT Mode: Toggles between standard Crash Cymbal and a tight, pingy Ride Cymbal.
 */
class Engine808_Cymbal
{
public:
    Engine808_Cymbal() noexcept
    {
        reset();
    }

    ~Engine808_Cymbal() noexcept = default;

    //==========================================================================
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
        invSampleRate = 1.0f / sampleRate;

        bodyBpf.reset();
        bodyHpf.reset();
        sizzleBpf.reset();
        sizzleHpf.reset();
        dcBlocker.prepare(sampleRate);

        reset();
    }

    void reset() noexcept
    {
        active = false;
        velocity = 0.0f;

        // Pre-stagger phases to simulate free-running analog Schmitt-trigger inverters
        phases = { 0.0f, 0.166f, 0.333f, 0.5f, 0.666f, 0.833f };

        sizzleEnv = 0.0f;
        bodyEnv = 0.0f;
        slewedEnv = 0.0f;

        bodyBpf.reset();
        bodyHpf.reset();
        sizzleBpf.reset();
        sizzleHpf.reset();
        dcBlocker.reset();
    }

    void trigger(float newVelocity, bool isAlt = false) noexcept
    {
        if (newVelocity <= 0.0001f)
            return;

        velocity = std::clamp(newVelocity, 0.01f, 1.0f);
        active = true;

        sizzleEnv = velocity;
        bodyEnv = velocity;
        slewedEnv = 0.0f;

        juce::ignoreUnused(isAlt);
    }

    [[nodiscard]] bool isActive() const noexcept
    {
        return active;
    }

    //==========================================================================
    /**
     * Processes one audio sample.
     *
     * @param tune      Pitch shift offset [-1.0, 1.0] (default 0.0 = nominal 808 pitch)
     * @param attack    Attack rise time [0.0, 1.0] (0.0 = instant stick hit, 1.0 = cymbal roll swell)
     * @param decayMs   Decay time in milliseconds (controls the 3440 Hz body sustain)
     * @param tone      Crossfade between 3440 Hz gong body (0.0) and 7100 Hz high sizzle (1.0)
     * @param snappy    Stick strike impact bite and VCA saturation [0.0, 1.0]
     * @param isAlt     False = 808 Crash Cymbal, True = 808 Ride / Ping Cymbal
     * @return Mono audio sample
     */
    [[nodiscard]] float processSample(float tune,
                                      float attack,
                                      float decayMs,
                                      float tone,
                                      float snappy,
                                      bool isAlt = false) noexcept
    {
        if (!active && slewedEnv < 1.0e-5f)
            return 0.0f;

        constexpr float kLn001 = -6.907755f; // -60dB decay constant

        // =====================================================================
        // 1. 6-SCHMITT-TRIGGER METALLIC CORE (EXACT 808 SPICE FREQUENCIES)
        // =====================================================================
        static constexpr std::array<float, 6> kBaseFreqs = {
            800.0f, // Osc 1
            540.0f, // Osc 2
            522.7f, // Osc 3
            369.6f, // Osc 4
            304.4f, // Osc 5
            205.3f  // Osc 6
        };

        const float clampedTune = std::clamp(tune, -1.0f, 1.0f);
        const float pitchMult = std::pow(1.35f, clampedTune);

        float metallicSum = 0.0f;

        for (size_t i = 0; i < 6; ++i)
        {
            const float freq = std::clamp(kBaseFreqs[i] * pitchMult, 20.0f, sampleRate * 0.45f);
            const float dt = freq * invSampleRate;

            metallicSum += generatePolyBlepPulse(phases[i], dt, 0.485f);

            phases[i] += dt;
            if (phases[i] >= 1.0f)
                phases[i] -= 1.0f;
        }

        metallicSum *= (1.0f / 6.0f);

        // =====================================================================
        // 2. DUAL ASYMMETRIC ENVELOPE PATHS
        // =====================================================================
        // Path 1: High sizzle decay (~180ms T60 on Crash, ~100ms on Ride).
        // Drops rapidly so the high-frequency splash clears out early.
        const float sizzleT60 = isAlt ? 0.100f : 0.180f;
        const float sizzleDecayCoeff = std::exp(kLn001 / (sizzleT60 * sampleRate));
        sizzleEnv = Dsp::flushDenormal(sizzleEnv * sizzleDecayCoeff);

        // Path 2: Body gong decay (350ms to 1400ms T60, modulated by DECAY knob).
        // On Ride mode (isAlt), decay is tighter (180ms to 650ms).
        const float baseDecay = isAlt ? 0.400f : 0.750f;
        const float bodyT60 = std::clamp(decayMs * (baseDecay / 200.0f), 0.180f, 1.400f);
        const float bodyDecayCoeff = std::exp(kLn001 / (bodyT60 * sampleRate));
        bodyEnv = Dsp::flushDenormal(bodyEnv * bodyDecayCoeff);

        // Attack slew filter (0ms instant punch to 40ms swell/roll)
        const float attackNorm = std::clamp(attack, 0.0f, 1.0f);
        const float maxEnv = std::max(sizzleEnv, bodyEnv);
        if (attackNorm <= 0.001f)
        {
            slewedEnv = maxEnv;
        }
        else
        {
            const float attackTime = 0.0001f + 0.040f * (attackNorm * attackNorm);
            const float attackCoeff = std::exp(-invSampleRate / attackTime);
            slewedEnv = attackCoeff * slewedEnv + (1.0f - attackCoeff) * maxEnv;
            slewedEnv = Dsp::flushDenormal(slewedEnv);
        }

        if (sizzleEnv < 1.0e-5f && bodyEnv < 1.0e-5f && slewedEnv < 1.0e-5f)
        {
            active = false;
            sizzleEnv = 0.0f;
            bodyEnv = 0.0f;
            slewedEnv = 0.0f;
            return 0.0f;
        }

        // =====================================================================
        // 3. PARALLEL BANDPASS FILTER NETWORK (3440 Hz & 7100 Hz)
        // =====================================================================
        const float clampedTone = std::clamp(tone, 0.0f, 1.0f);

        // --- Path A: Body / Gong Filter (3440 Hz) ---
        const float bodyCenter = isAlt ? 4200.0f : 3440.0f;
        float bodyBpfLp = 0.0f, bodyBpfOut = 0.0f, bodyBpfHp = 0.0f;
        bodyBpf.process(metallicSum, bodyCenter, 3.2f, sampleRate, bodyBpfLp, bodyBpfOut, bodyBpfHp);

        // Highpass filter at 2200 Hz to remove low-end rumble
        float bodyHpLp = 0.0f, bodyHpBp = 0.0f, bodyHpOut = 0.0f;
        bodyHpf.process(bodyBpfOut, 2200.0f, 0.707f, sampleRate, bodyHpLp, bodyHpBp, bodyHpOut);

        // Modulate with the longer body envelope
        const float bodySignal = bodyHpOut * bodyEnv;

        // --- Path B: High Sizzle Filter (7100 Hz) ---
        float sizzleBpfLp = 0.0f, sizzleBpfOut = 0.0f, sizzleBpfHp = 0.0f;
        sizzleBpf.process(metallicSum, 7100.0f, 2.6f, sampleRate, sizzleBpfLp, sizzleBpfOut, sizzleBpfHp);

        // Highpass filter at 5500 Hz for air sizzle
        float sizzleHpLp = 0.0f, sizzleHpBp = 0.0f, sizzleHpOut = 0.0f;
        sizzleHpf.process(sizzleBpfOut, 5500.0f, 0.707f, sampleRate, sizzleHpLp, sizzleHpBp, sizzleHpOut);

        // Modulate with the fast sizzle envelope
        const float sizzleSignal = sizzleHpOut * sizzleEnv;

        // =====================================================================
        // 4. TONE CROSSFADE & VCA SATURATION
        // =====================================================================
        // Tone blends Path A (Body) and Path B (Sizzle)
        const float bodyWeight   = (1.2f - 0.7f * clampedTone);
        const float sizzleWeight = (0.3f + 0.9f * clampedTone);
        const float combinedCymbal = (bodySignal * bodyWeight) + (sizzleSignal * sizzleWeight);

        // Snappy adds stick tip transient impact drive
        const float clampedSnappy = std::clamp(snappy, 0.0f, 1.0f);
        const float vcaDrive = 1.0f + 0.5f * clampedSnappy;

        // Slew envelope modulation and analog VCA soft saturation
        const float attackScale = (maxEnv > 1.0e-5f) ? (slewedEnv / maxEnv) : 1.0f;
        const float saturatedSignal = Dsp::fastTanh(combinedCymbal * attackScale * vcaDrive * 2.5f);

        // Calibrated mix level (-8dB nominal)
        const float voiceSample = saturatedSignal * 0.38f;

        return dcBlocker.process(voiceSample);
    }

private:
    //==========================================================================
    /** PolyBLEP residual function for band-limited step discontinuities */
    [[nodiscard]] static inline float polyBlep(float t, float dt) noexcept
    {
        if (t < dt)
        {
            t /= dt;
            return t + t - t * t - 1.0f;
        }
        if (t > 1.0f - dt)
        {
            t = (t - 1.0f) / dt;
            return t * t + t + t + 1.0f;
        }
        return 0.0f;
    }

    /** Generates anti-aliased pulse wave with custom duty cycle */
    [[nodiscard]] static inline float generatePolyBlepPulse(float phase, float dt, float duty) noexcept
    {
        float val = (phase < duty) ? 1.0f : -1.0f;
        val += polyBlep(phase, dt);
        val -= polyBlep(std::fmod(phase + (1.0f - duty), 1.0f), dt);
        return val;
    }

    /** 2-pole State Variable Filter with trapezoidal integration */
    struct StateVariableFilter
    {
        float s1 { 0.0f };
        float s2 { 0.0f };

        void reset() noexcept
        {
            s1 = 0.0f;
            s2 = 0.0f;
        }

        void process(float in, float cutoffHz, float q, float fs, float& lp, float& bp, float& hp) noexcept
        {
            const float clampedCutoff = std::clamp(cutoffHz, 20.0f, fs * 0.45f);
            const float safeQ = std::max(0.2f, q);

            const float g = std::tan(Dsp::kPi * clampedCutoff / fs);
            const float damping = 1.0f / safeQ;
            const float denom = 1.0f / (1.0f + g * (g + damping));

            hp = (in - (g + damping) * s1 - s2) * denom;
            bp = g * hp + s1;
            s1 = Dsp::flushDenormal(g * hp + bp);
            lp = g * bp + s2;
            s2 = Dsp::flushDenormal(g * bp + lp);
        }
    };

    float sampleRate    { 44100.0f };
    float invSampleRate { 1.0f / 44100.0f };
    bool  active        { false };
    float velocity      { 0.0f };

    // Oscillator phases for the 6 Schmitt triggers
    std::array<float, 6> phases { 0.0f, 0.166f, 0.333f, 0.5f, 0.666f, 0.833f };

    // Dual envelopes
    float sizzleEnv     { 0.0f };
    float bodyEnv       { 0.0f };
    float slewedEnv     { 0.0f };

    // DSP components from DspUtils.h
    Dsp::DcBlocker      dcBlocker;
    StateVariableFilter bodyBpf;
    StateVariableFilter bodyHpf;
    StateVariableFilter sizzleBpf;
    StateVariableFilter sizzleHpf;
};

} // namespace SimpleX0X