#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include "DspUtils.h"

namespace SimpleX0X
{

/**
 * @class Engine808_Hat
 * @brief Physically-modeled circuit of the Roland TR-808 Hi-Hats (Closed and Open).
 *
 * Hardware Circuit Emulation:
 * - 6-Schmitt-Trigger Metallic Core: Exact SPICE-measured frequencies:
 *   800.0 Hz, 540.0 Hz, 522.7 Hz, 369.6 Hz, 304.4 Hz, 205.3 Hz.
 * - Staggered free-running oscillator phases to prevent artificial sum phase-locking.
 * - Dynamic Dual-Stage Filtering:
 *     * Standard Mode: High-passed at 6600 Hz for pure high-end sizzle.
 *     * ALT Mode (Crash/Slosh Hat): Drops cutoff to 3900 Hz, unleashing the
 *       heavy brass inharmonic cluster for a huge washy crash-hat.
 * - Anti-click analog choke mechanism (<2ms slew) for instantaneous Open-Hat cutoff.
 */
class Engine808_Hat
{
public:
    enum class HatType
    {
        Closed,
        Open
    };

    Engine808_Hat() noexcept
    {
        reset();
    }

    ~Engine808_Hat() noexcept = default;

    //==========================================================================
    void prepare(double newSampleRate, HatType type = HatType::Closed) noexcept
    {
        sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
        invSampleRate = 1.0f / sampleRate;
        hatType = type;

        bandpassFilter.reset();
        highpassFilter.reset();
        dcBlocker.prepare(sampleRate);

        reset();
    }

    void setType(HatType type) noexcept
    {
        hatType = type;
    }

    void reset() noexcept
    {
        active = false;
        isChoking = false;
        velocity = 0.0f;

        // Pre-stagger phases to simulate free-running analog hardware
        phases = { 0.0f, 0.166f, 0.333f, 0.5f, 0.666f, 0.833f };

        envelope = 0.0f;
        slewedEnvelope = 0.0f;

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
        isChoking = false;

        envelope = velocity;
        slewedEnvelope = 0.0f;

        juce::ignoreUnused(isAlt);
    }

    /** Chokes the sounding hat immediately via an anti-click micro-decay */
    void choke() noexcept
    {
        if (active)
            isChoking = true;
    }

    [[nodiscard]] bool isActive() const noexcept
    {
        return active;
    }

    //==========================================================================
    /**
     * Processes one audio sample.
     *
     * @param tune      Pitch shift factor [-1.0, 1.0] (default 0.0 = nominal 808 pitch)
     * @param attack    Attack rise time [0.0, 1.0] (0.0 = instant stick tip, 1.0 = soft swell)
     * @param decayMs   Decay time in milliseconds
     * @param tone      Bandpass / Highpass cutoff brightness [0.0, 1.0]
     * @param snappy    Stick impact punch & VCA drive [0.0, 1.0]
     * @param isAlt     False = Standard 808 Hat, True = Alternate voicing (Pedal / Crash Slosh)
     * @return Mono audio sample
     */
    [[nodiscard]] float processSample(float tune,
                                      float attack,
                                      float decayMs,
                                      float tone,
                                      float snappy,
                                      bool isAlt = false) noexcept
    {
        if (!active && slewedEnvelope < 1.0e-5f)
            return 0.0f;

        constexpr float kLn001 = -6.907755f; // -60dB decay factor

        // =====================================================================
        // 1. 6-SCHMITT-TRIGGER METALLIC CORE (EXACT 808 SPICE FREQUENCIES)
        // =====================================================================
        static constexpr std::array<float, 6> kBaseFreqs = {
            800.0f, // Osc 1 (Cowbell G5 +35c)
            540.0f, // Osc 2 (Cowbell C#5 -45c)
            522.7f, // Osc 3 (C5 -2c)
            369.6f, // Osc 4 (F#4 -2c)
            304.4f, // Osc 5 (D#4 -38c)
            205.3f  // Osc 6 (G#3 -20c)
        };

        const float clampedTune = std::clamp(tune, -1.0f, 1.0f);
        const float pitchMult = std::pow(1.4f, clampedTune);

        float metallicSum = 0.0f;

        for (size_t i = 0; i < 6; ++i)
        {
            const float freq = std::clamp(kBaseFreqs[i] * pitchMult, 20.0f, sampleRate * 0.45f);
            const float dt = freq * invSampleRate;

            // 48.5% asymmetrical duty cycle provides rich bronze harmonic teeth
            metallicSum += generatePolyBlepPulse(phases[i], dt, 0.485f);

            phases[i] += dt;
            if (phases[i] >= 1.0f)
                phases[i] -= 1.0f;
        }

        metallicSum *= (1.0f / 6.0f);

        // =====================================================================
        // 2. ENVELOPE GENERATOR (CLOSED VS OPEN VS ALT)
        // =====================================================================
        if (isChoking)
        {
            // Rapid ~1.5ms anti-click exponential choke dump
            const float chokeCoeff = std::exp(kLn001 / (0.0015f * sampleRate));
            envelope = Dsp::flushDenormal(envelope * chokeCoeff);

            if (envelope < 1.0e-4f)
            {
                active = false;
                isChoking = false;
                envelope = 0.0f;
                slewedEnvelope = 0.0f;
                return 0.0f;
            }
        }
        else
        {
            float decayT60 = 0.050f;

            if (hatType == HatType::Closed)
            {
                // Closed Hat: 50ms standard vs 80ms Pedal Hat
                const float baseDecay = isAlt ? 0.080f : 0.050f;
                decayT60 = std::clamp(decayMs * (baseDecay / 200.0f), 0.020f, 0.160f);
            }
            else
            {
                // Open Hat: 350ms standard vs 750ms Crash/Slosh Hat
                const float baseDecay = isAlt ? 0.750f : 0.350f;
                decayT60 = std::clamp(decayMs * (baseDecay / 200.0f), 0.090f, 1.400f);
            }

            const float decayCoeff = std::exp(kLn001 / (decayT60 * sampleRate));
            envelope = Dsp::flushDenormal(envelope * decayCoeff);
        }

        // Continuous attack slew (0ms crisp stick strike to 35ms soft swell)
        const float attackNorm = std::clamp(attack, 0.0f, 1.0f);
        if (attackNorm <= 0.001f)
        {
            slewedEnvelope = envelope;
        }
        else
        {
            const float attackTime = 0.0001f + 0.035f * (attackNorm * attackNorm);
            const float attackCoeff = std::exp(-invSampleRate / attackTime);
            slewedEnvelope = attackCoeff * slewedEnvelope + (1.0f - attackCoeff) * envelope;
            slewedEnvelope = Dsp::flushDenormal(slewedEnvelope);
        }

        if (envelope < 1.0e-5f && slewedEnvelope < 1.0e-5f)
        {
            active = false;
            envelope = 0.0f;
            slewedEnvelope = 0.0f;
            return 0.0f;
        }

        // =====================================================================
        // 3. DYNAMIC FILTER NETWORK (STANDRAD SIZZLE VS ALT CRASH/SLOSH)
        // =====================================================================
        const float clampedTone = std::clamp(tone, 0.0f, 1.0f);

        float bpfCenter = 7100.0f;
        float bpfQ = 2.5f;
        float hpfCutoff = 6600.0f;

        if (hatType == HatType::Closed)
        {
            if (isAlt)
            {
                // Pedal Hat: Warmer foot "chick" with softer highs
                bpfCenter = std::clamp(5600.0f * std::pow(1.3f, (clampedTone - 0.5f) * 2.0f), 3000.0f, 9500.0f);
                bpfQ = 2.0f;
                hpfCutoff = std::clamp(5000.0f * std::pow(1.25f, (clampedTone - 0.5f) * 2.0f), 2500.0f, 8500.0f);
            }
            else
            {
                // Standard 808 Closed Hat: Crisp, razor-sharp stick tip strike
                bpfCenter = std::clamp(7100.0f * std::pow(1.3f, (clampedTone - 0.5f) * 2.0f), 4000.0f, 12000.0f);
                bpfQ = 2.4f + (clampedTone * 1.2f);
                hpfCutoff = std::clamp(6600.0f * std::pow(1.25f, (clampedTone - 0.5f) * 2.0f), 3500.0f, 10500.0f);
            }
        }
        else // Open Hat
        {
            if (isAlt)
            {
                // Crash / Slosh Hat: Drops cutoff to 3900 Hz, unleashing the heavy
                // brass inharmonic cluster for a massive washy crash-hat!
                bpfCenter = std::clamp(4800.0f * std::pow(1.35f, (clampedTone - 0.5f) * 2.0f), 2500.0f, 8500.0f);
                bpfQ = 1.6f + (clampedTone * 0.8f); // wider, washy Q
                hpfCutoff = std::clamp(3900.0f * std::pow(1.3f, (clampedTone - 0.5f) * 2.0f), 1800.0f, 7000.0f);
            }
            else
            {
                // Standard 808 Open Hat: Classic tight bronze sizzle
                bpfCenter = std::clamp(7100.0f * std::pow(1.3f, (clampedTone - 0.5f) * 2.0f), 4000.0f, 12000.0f);
                bpfQ = 2.5f + (clampedTone * 1.2f);
                hpfCutoff = std::clamp(6600.0f * std::pow(1.25f, (clampedTone - 0.5f) * 2.0f), 3500.0f, 10500.0f);
            }
        }

        float bpLp = 0.0f, bpOut = 0.0f, bpHp = 0.0f;
        bandpassFilter.process(metallicSum, bpfCenter, bpfQ, sampleRate, bpLp, bpOut, bpHp);

        float hpLp = 0.0f, hpBp = 0.0f, hpOut = 0.0f;
        highpassFilter.process(bpOut, hpfCutoff, 1.2f, sampleRate, hpLp, hpBp, hpOut);

        // =====================================================================
        // 4. VCA SATURATION & OUTPUT SCALING
        // =====================================================================
        const float clampedSnappy = std::clamp(snappy, 0.0f, 1.0f);
        const float vcaDrive = (isAlt && hatType == HatType::Open) ? (1.3f + 0.6f * clampedSnappy)
                                                                   : (1.0f + 0.45f * clampedSnappy);

        const float saturatedSignal = Dsp::fastTanh(hpOut * slewedEnvelope * vcaDrive * 2.4f);

        // Pad to nominal kit level
        const float outScale = (isAlt && hatType == HatType::Open) ? 0.42f : 0.38f;
        const float voiceSample = saturatedSignal * outScale;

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
    bool  isChoking     { false };
    float velocity      { 0.0f };

    HatType hatType     { HatType::Closed };

    // Oscillator phases for the 6 Schmitt triggers
    std::array<float, 6> phases { 0.0f, 0.166f, 0.333f, 0.5f, 0.666f, 0.833f };

    // Envelope
    float envelope       { 0.0f };
    float slewedEnvelope { 0.0f };

    // DSP components from DspUtils.h
    Dsp::DcBlocker      dcBlocker;
    StateVariableFilter bandpassFilter;
    StateVariableFilter highpassFilter;
};

} // namespace SimpleX0X