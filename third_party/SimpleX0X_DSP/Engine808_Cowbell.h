#pragma once

#include <cmath>
#include <algorithm>
#include "DspUtils.h"

namespace SimpleX0X
{

/**
 * @class Engine808_Cowbell
 * @brief Physically-modeled circuit of the Roland TR-808 Cowbell (CB).
 *
 * Analog Circuit Modeling:
 * - Dual Schmitt-Trigger Inverters: 540 Hz (C#5 -45c) and 800 Hz (G5 +35c)
 *   with 48% asymmetrical pulse duty cycle to inject authentic even harmonics.
 * - Swing-Type Overdriven VCA: Emulates the discrete transistor non-linearities
 *   and half-wave rectification that produce the 260 Hz and 1340 Hz intermodulation
 *   sum/difference products—the signature metallic "twing".
 * - Authentic 850 Hz Resonant Bandpass Filter: Accurately placed to resonate
 *   the fundamental beating pair instead of filtering them away.
 * - Dual-Stage RC Envelope: 50ms initial saturated stick "clunk" transitioning
 *   into a 500ms sustained bell-body resonance ring.
 */
class Engine808_Cowbell
{
public:
    Engine808_Cowbell() noexcept
    {
        reset();
    }

    ~Engine808_Cowbell() noexcept = default;

    //==========================================================================
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
        invSampleRate = 1.0f / sampleRate;

        bandpassFilter.reset();
        highpassFilter.reset();
        dcBlocker.prepare(sampleRate);

        reset();
    }

    void reset() noexcept
    {
        active = false;
        velocity = 0.0f;

        phase1 = 0.0f;
        phase2 = 0.0f;

        impactEnv = 0.0f;
        ringEnv = 0.0f;
        slewedEnv = 0.0f;

        bandpassFilter.reset();
        highpassFilter.reset();
        dcBlocker.reset();
    }

    void trigger(float newVelocity, bool isAlt = false) noexcept
    {
        if (newVelocity <= 0.0001f)
            return;

        velocity = std::clamp(newVelocity, 0.01f, 1.0f);
        active = true;

        // Reset phases with slight offset mimicking analog power-on latching
        phase1 = 0.0f;
        phase2 = 0.33f;

        impactEnv = velocity;
        ringEnv = velocity;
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
     */
    [[nodiscard]] float processSample(float tune,
                                      float attack,
                                      float decayMs,
                                      float tone,
                                      float punch,
                                      bool isAlt = false) noexcept
    {
        if (!active && slewedEnv < 1.0e-5f)
            return 0.0f;

        constexpr float kLn001 = -6.907755f; // -60dB decay constant

        // =====================================================================
        // 1. DUAL ASYMMETRICAL SCHMITT-TRIGGER OSCILLATORS
        // =====================================================================
        // Standard 808: 540 Hz and 800 Hz (imperfect fifth ratio ~1.481)
        // Alt (Agogo):   720 Hz and 1066 Hz
        const float clampedTune = std::clamp(tune, -1.0f, 1.0f);
        const float pitchMult = std::pow(1.5f, clampedTune);

        const float baseFreq1 = isAlt ? 720.0f : 540.0f;
        const float baseFreq2 = isAlt ? 1066.0f : 800.0f;

        const float f1 = std::clamp(baseFreq1 * pitchMult, 40.0f, sampleRate * 0.45f);
        const float f2 = std::clamp(baseFreq2 * pitchMult, 60.0f, sampleRate * 0.45f);

        const float dt1 = f1 * invSampleRate;
        const float dt2 = f2 * invSampleRate;

        // 47.98% asymmetrical duty cycle (Roland HD14584 hardware standard)
        // This injects the crucial even harmonics (2nd, 4th) missing in 50% square waves
        constexpr float kDutyCycle = 0.48f;
        const float osc1 = generatePolyBlepPulse(phase1, dt1, kDutyCycle);
        const float osc2 = generatePolyBlepPulse(phase2, dt2, kDutyCycle);

        phase1 += dt1;
        if (phase1 >= 1.0f)
            phase1 -= 1.0f;

        phase2 += dt2;
        if (phase2 >= 1.0f)
            phase2 -= 1.0f;

        // =====================================================================
        // 2. DUAL-STAGE RC ENVELOPE GENERATOR
        // =====================================================================
        // Initial transient stick "clunk" (~45ms T60, modeling capacitor C9)
        const float impactDecayCoeff = std::exp(kLn001 / (0.045f * sampleRate));
        impactEnv = Dsp::flushDenormal(impactEnv * impactDecayCoeff);

        // Sustained bell body ring (~150ms to 850ms, modeling capacitor C34)
        const float ringT60 = std::clamp(decayMs * 0.0018f, 0.120f, 0.850f);
        const float ringDecayCoeff = std::exp(kLn001 / (ringT60 * sampleRate));
        ringEnv = Dsp::flushDenormal(ringEnv * ringDecayCoeff);

        // Combine envelopes: the first 50ms has high transient weight
        const float clampedPunch = std::clamp(punch, 0.0f, 1.0f);
        const float combinedEnvelope = (impactEnv * (0.8f + 1.2f * clampedPunch)) + (ringEnv * 0.70f);

        // Continuous attack slew (0ms punch to 35ms soft mallet swell)
        const float attackNorm = std::clamp(attack, 0.0f, 1.0f);
        if (attackNorm <= 0.001f)
        {
            slewedEnv = combinedEnvelope;
        }
        else
        {
            const float attackTime = 0.0001f + 0.035f * (attackNorm * attackNorm);
            const float attackCoeff = std::exp(-invSampleRate / attackTime);
            slewedEnv = attackCoeff * slewedEnv + (1.0f - attackCoeff) * combinedEnvelope;
            slewedEnv = Dsp::flushDenormal(slewedEnv);
        }

        if (impactEnv < 1.0e-5f && ringEnv < 1.0e-5f && slewedEnv < 1.0e-5f)
        {
            active = false;
            slewedEnv = 0.0f;
            return 0.0f;
        }

        // =====================================================================
        // 3. ROLAND "SWING-TYPE" VCA (THE METALLIC TWING CORE)
        // =====================================================================
        // In the TR-808, each oscillator passes through a discrete PNP stage
        // that half-wave rectifies and asymmetrically distorts the signal.
        // During the initial 50ms strike, heavy overdrive creates the crunchy,
        // metallic sum/difference intermodulation beating (260 Hz and 1340 Hz).
        const float dynamicDrive = 1.2f + 3.5f * impactEnv * (0.6f + 0.6f * clampedPunch);

        // Asymmetrical half-wave rectification and saturation for each oscillator
        auto swingVca = [](float osc, float drive) noexcept -> float {
            const float halfWave = (osc > 0.0f) ? osc * 1.6f : osc * 0.25f;
            return Dsp::fastTanh(halfWave * drive);
        };

        const float vca1 = swingVca(osc1, dynamicDrive);
        const float vca2 = swingVca(osc2, dynamicDrive);

        // Sum the intermodulated signals with dynamic envelope modulation
        const float mixedVca = (vca1 + vca2) * slewedEnv;

        // =====================================================================
        // 4. AUTHENTIC 850 Hz BANDPASS FILTER
        // =====================================================================
        // Center frequency: Nominal ~850 Hz (or ~1150 Hz for Alt Agogo)
        // This sits right on the 800 Hz fundamental and catches the 540 Hz tone,
        // creating the resonant hollow cowbell clank.
        const float clampedTone = std::clamp(tone, 0.0f, 1.0f);
        const float baseBpf = isAlt ? 1150.0f : 850.0f;
        const float bpfFreq = std::clamp(baseBpf * std::pow(1.35f, (clampedTone - 0.5f) * 2.0f), 550.0f, 2200.0f);
        const float bpfQ = 3.2f + (clampedTone * 1.5f);

        float bpLp = 0.0f, bpOut = 0.0f, bpHp = 0.0f;
        bandpassFilter.process(mixedVca, bpfFreq, bpfQ, sampleRate, bpLp, bpOut, bpHp);

        // Highpass filter at ~380 Hz to cleanly cut out sub-octave motor-boating
        float hpLp = 0.0f, hpBp = 0.0f, hpOut = 0.0f;
        highpassFilter.process(bpOut, 380.0f, 0.707f, sampleRate, hpLp, hpBp, hpOut);

        // Output stage saturation and calibrated -8dB nominal kit level
        const float finalSignal = Dsp::fastTanh(hpOut * 1.8f) * 0.45f;

        return dcBlocker.process(finalSignal);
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

    // Oscillator phases
    float phase1 { 0.0f };
    float phase2 { 0.0f };

    // Envelopes
    float impactEnv { 0.0f };
    float ringEnv   { 0.0f };
    float slewedEnv { 0.0f };

    // DSP components from DspUtils.h
    Dsp::DcBlocker      dcBlocker;
    StateVariableFilter bandpassFilter;
    StateVariableFilter highpassFilter;
};

} // namespace SimpleX0X