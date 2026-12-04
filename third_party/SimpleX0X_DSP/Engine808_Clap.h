#pragma once

#include <cmath>
#include <algorithm>
#include "DspUtils.h"

namespace SimpleX0X
{

/**
 * @class Engine808_Clap
 * @brief Circuit model of the Roland TR-808 Hand Clap (CP) & Maracas (MA).
 *
 * Analog Physics Emulation:
 * - Transistor Avalanche Noise Conditioning: 1-pole gentle analog rolloff to remove
 *   sterile digital white noise harshness.
 * - Dual-Formant Acoustic Network:
 *     * Formant 1 (Body): Resonant bandpass (~1050 Hz) modeling the cupped palm cavity.
 *     * Formant 2 (Air/Sizzle): Secondary bandpass (~2350 Hz) modeling skin slap and room dispersion.
 * - Dual-Slope Leaky Capacitor Tail: Models the discrete OTA VCA discharge where
 *   the slap drops off initially, but leaves an organic, diffuse reverb tail that rings musically.
 * - Subtle Analog Flam Jitter: Realistic discrete pulse micro-spacing between the 3 early slaps.
 */
class Engine808_Clap
{
public:
    Engine808_Clap() noexcept
    {
        reset();
    }

    ~Engine808_Clap() noexcept = default;

    //==========================================================================
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
        invSampleRate = 1.0f / sampleRate;

        bodyFilter.reset();
        airFilter.reset();
        maracasFilter.reset();
        dcBlocker.prepare(sampleRate);

        reset();
    }

    void reset() noexcept
    {
        active = false;
        velocity = 0.0f;

        // Hand Clap envelope states
        clapBurstIndex = 0;
        clapBurstTimerSamples = 0;
        clapRawEnvelope = 0.0f;
        clapTailSlowEnvelope = 0.0f;
        clapSlewedEnvelope = 0.0f;

        // Maracas envelope states
        maracasEnv = 0.0f;
        maracasAttackState = 0.0f;

        // Noise coloring state
        noiseColorState = 0.0f;

        bodyFilter.reset();
        airFilter.reset();
        maracasFilter.reset();
        dcBlocker.reset();
        noiseGen.setSeed(0x808C1A9u);
    }

    void trigger(float newVelocity, bool isMaracas = false) noexcept
    {
        if (newVelocity <= 0.0001f)
            return;

        velocity = std::clamp(newVelocity, 0.01f, 1.0f);
        active = true;

        if (!isMaracas)
        {
            clapBurstIndex = 0;
            clapBurstTimerSamples = 0;
            clapRawEnvelope = getBurstGain(0) * velocity;
            clapTailSlowEnvelope = 0.0f;
            clapSlewedEnvelope = 0.0f;
        }
        else
        {
            maracasEnv = velocity;
            maracasAttackState = 0.0f;
        }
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
                                      float snappy,
                                      bool isMaracas = false) noexcept
    {
        if (!active && clapSlewedEnvelope < 1.0e-5f && maracasAttackState < 1.0e-5f)
            return 0.0f;

        // Standard -60dB decay constant: ln(0.001) ~= -6.907755
        constexpr float kLn001 = -6.907755f;

        // --- Transistor Noise Conditioning ---
        // Gentle analog 1-pole pinking rolloff at ~9 kHz removes digital harshness
        const float rawNoise = noiseGen.nextFloat();
        noiseColorState = Dsp::flushDenormal(0.68f * noiseColorState + 0.32f * rawNoise);
        const float coloredNoise = noiseColorState;

        float voiceSample = 0.0f;

        if (!isMaracas)
        {
            // =================================================================
            // 808 HAND CLAP CIRCUIT MODEL
            // =================================================================

            // Analog pulse spacing between the early micro-flams (~11.2ms)
            const int burstIntervalSamples = static_cast<int>(0.0112f * sampleRate);

            // Fast decay for the initial slaps (~13ms T60) so each individual
            // strike drops distinctly without smearing into continuous noise
            const float earlyBurstDecayCoeff = std::exp(kLn001 / (0.013f * sampleRate));

            // Dual-slope analog tail decay:
            // Fast body decay T60: 100ms to 550ms
            const float tailT60Body = std::clamp(decayMs * 0.0016f, 0.100f, 0.550f);
            const float tailDecayCoeffBody = std::exp(kLn001 / (tailT60Body * sampleRate));

            // Slow diffuse reverb sizzle T60: 250ms to 1200ms
            const float tailT60Slow = tailT60Body * 2.2f;
            const float tailDecayCoeffSlow = std::exp(kLn001 / (tailT60Slow * sampleRate));

            if (clapBurstIndex < 3)
            {
                // Early rapid bursts (slaps 0, 1, 2)
                clapRawEnvelope *= earlyBurstDecayCoeff;
                clapBurstTimerSamples++;

                if (clapBurstTimerSamples >= burstIntervalSamples)
                {
                    clapBurstTimerSamples = 0;
                    clapBurstIndex++;
                    const float nextGain = getBurstGain(clapBurstIndex) * velocity;
                    clapRawEnvelope = std::max(clapRawEnvelope, nextGain);
                }
            }
            else
            {
                // 4th Burst opens into the dual-slope analog decay tail
                if (clapBurstIndex == 3)
                {
                    // Charge the slow diffuse capacitor on the 4th hit
                    clapTailSlowEnvelope = clapRawEnvelope * 0.35f;
                    clapBurstIndex = 4;
                }

                clapRawEnvelope *= tailDecayCoeffBody;
                clapTailSlowEnvelope *= tailDecayCoeffSlow;
            }

            clapRawEnvelope = Dsp::flushDenormal(clapRawEnvelope);
            clapTailSlowEnvelope = Dsp::flushDenormal(clapTailSlowEnvelope);

            // Combine fast body decay + lingering diffuse tail (70% body / 30% reverb tail)
            const float combinedRawEnv = clapRawEnvelope + clapTailSlowEnvelope;

            // Attack slew filter:
            // attack = 0.0 -> instant sharp crack
            // attack = 1.0 -> slow ambient swell (~35ms)
            const float attackNorm = std::clamp(attack, 0.0f, 1.0f);
            if (attackNorm <= 0.001f)
            {
                clapSlewedEnvelope = combinedRawEnv;
            }
            else
            {
                const float attackTime = 0.0001f + 0.035f * (attackNorm * attackNorm);
                const float attackCoeff = std::exp(-invSampleRate / attackTime);
                clapSlewedEnvelope = attackCoeff * clapSlewedEnvelope + (1.0f - attackCoeff) * combinedRawEnv;
                clapSlewedEnvelope = Dsp::flushDenormal(clapSlewedEnvelope);
            }

            if (clapBurstIndex >= 4 && clapSlewedEnvelope < 1.0e-5f)
            {
                active = false;
                clapSlewedEnvelope = 0.0f;
                clapRawEnvelope = 0.0f;
                clapTailSlowEnvelope = 0.0f;
            }

            // --- Dual-Formant Acoustic Filter Network ---
            const float clampedTune = std::clamp(tune, -1.0f, 1.0f);
            const float clampedTone = std::clamp(tone, 0.0f, 1.0f);
            const float clampedSnappy = std::clamp(snappy, 0.0f, 1.0f);

            // Formant 1: Woody palm body centered around 1050 Hz (Q ~3.4)
            const float bodyFreq = 1050.0f * std::pow(1.55f, clampedTune);
            const float bodyQ = 3.2f + clampedTone * 1.0f;
            float bodyLp = 0.0f, bodyBp = 0.0f, bodyHp = 0.0f;
            bodyFilter.process(coloredNoise, bodyFreq, bodyQ, sampleRate, bodyLp, bodyBp, bodyHp);

            // Formant 2: High skin slap & room dispersion centered around 2350 Hz (Q ~1.8)
            const float airFreq = 2350.0f * std::pow(1.45f, clampedTune);
            const float airQ = 1.8f + clampedTone * 1.2f;
            float airLp = 0.0f, airBp = 0.0f, airHp = 0.0f;
            airFilter.process(coloredNoise, airFreq, airQ, sampleRate, airLp, airBp, airHp);

            // Tone blends deep woody hollow body with high-frequency room air
            const float bodyMix = (1.1f - 0.45f * clampedTone);
            const float airMix  = (0.35f + 0.65f * clampedTone);
            const float acousticSignal = (bodyBp * bodyMix) + (airBp * airMix);

            // Snappy injects extra transient bite on early strikes
            const float transientBite = (bodyHp * 0.12f * clampedSnappy);
            const float modulatedSignal = (acousticSignal + transientBite) * clapSlewedEnvelope * (1.0f + 0.35f * clampedSnappy);

            // Analog VCA Saturation with calibrated nominal level
            voiceSample = Dsp::fastTanh(modulatedSignal * 1.8f) * 0.42f;
        }
        else
        {
            // =================================================================
            // 808 MARACAS CIRCUIT MODEL (ALT VOICE)
            // =================================================================

            const float maracasT60 = std::clamp(decayMs * 0.00045f, 0.030f, 0.150f);
            const float maracasDecayCoeff = std::exp(kLn001 / (maracasT60 * sampleRate));

            const float maracasRiseSeconds = 0.0005f + std::clamp(attack, 0.0f, 1.0f) * 0.025f;
            const float maracasRiseCoeff = std::exp(-invSampleRate / maracasRiseSeconds);

            maracasEnv = Dsp::flushDenormal(maracasEnv * maracasDecayCoeff);
            maracasAttackState = Dsp::flushDenormal(maracasRiseCoeff * maracasAttackState + (1.0f - maracasRiseCoeff) * maracasEnv);

            if (maracasAttackState < 1.0e-5f && maracasEnv < 1.0e-5f)
            {
                active = false;
                maracasAttackState = 0.0f;
                maracasEnv = 0.0f;
            }

            const float clampedTune = std::clamp(tune, -1.0f, 1.0f);
            const float hpfCutoff = 5200.0f * std::pow(1.5f, clampedTune);
            const float maracasQ = 1.4f + std::clamp(tone, 0.0f, 1.0f) * 1.5f;

            float lp = 0.0f, bp = 0.0f, hp = 0.0f;
            maracasFilter.process(coloredNoise, hpfCutoff, maracasQ, sampleRate, lp, bp, hp);

            const float beadSignal = hp + (bp * 0.3f * std::clamp(snappy, 0.0f, 1.0f));
            voiceSample = Dsp::fastTanh(beadSignal * maracasAttackState * 2.5f) * 0.35f;
        }

        return dcBlocker.process(voiceSample);
    }

private:
    //==========================================================================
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

    /** Palm strike burst accumulation levels */
    [[nodiscard]] static inline float getBurstGain(int burstIndex) noexcept
    {
        switch (burstIndex)
        {
            case 0:  return 0.72f; // 1st micro-slap
            case 1:  return 0.84f; // 2nd micro-slap
            case 2:  return 0.94f; // 3rd micro-slap
            case 3:  return 1.00f; // 4th primary impact + tail
            default: return 1.00f;
        }
    }

    float sampleRate    { 44100.0f };
    float invSampleRate { 1.0f / 44100.0f };
    bool  active        { false };
    float velocity      { 0.0f };

    // Hand Clap Multi-burst & Dual-slope Envelope
    int   clapBurstIndex         { 0 };
    int   clapBurstTimerSamples  { 0 };
    float clapRawEnvelope        { 0.0f };
    float clapTailSlowEnvelope   { 0.0f };
    float clapSlewedEnvelope     { 0.0f };

    // Maracas Envelope
    float maracasEnv             { 0.0f };
    float maracasAttackState     { 0.0f };

    // Analog Noise Color State
    float noiseColorState        { 0.0f };

    // DSP Components from DspUtils.h
    Dsp::FastNoise      noiseGen;
    Dsp::DcBlocker      dcBlocker;
    StateVariableFilter bodyFilter;
    StateVariableFilter airFilter;
    StateVariableFilter maracasFilter;
};

} // namespace SimpleX0X