#pragma once

#include <cmath>
#include <algorithm>
#include "DspUtils.h"

namespace SimpleX0X
{

/**
 * @class Engine909_SD
 * @brief Discrete circuit model of the Roland TR-909 Snare Drum.
 *
 * Hardware Circuit Emulation (From Roland TR-909 Service Manual):
 * - Drum Voice: Two analog Triangle VCOs (VCO-1 ~185 Hz & VCO-2 ~315 Hz)
 *   providing the low-end wooden punch without filter instability.
 * - Pitch Kick Envelope: Downward pitch drop (~15ms) on both VCOs for the stick crack.
 * - Snappy Voice: Bandpass-filtered analog noise where:
 *     * TONE controls the noise decay duration (100ms - 450ms).
 *     * SNAPPY controls the noise volume/gain over the VCO body.
 * - ALT Mode: 90s Overdriven Hardcore Desk Snare with asymmetric mixer saturation.
 */
class Engine909_SD
{
public:
    Engine909_SD() noexcept
    {
        reset();
    }

    ~Engine909_SD() noexcept = default;

    //==========================================================================
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
        invSampleRate = 1.0f / sampleRate;

        wireFilter.reset();
        deskEq.reset();
        dcBlocker.prepare(sampleRate);

        reset();
    }

    void reset() noexcept
    {
        active = false;
        velocity = 0.0f;

        phase1 = 0.0f;
        phase2 = 0.0f;

        pitchEnv = 0.0f;
        bodyAmpEnv = 0.0f;
        wireAmpEnv = 0.0f;
        slewedEnv = 0.0f;
        stickClick = 0.0f;

        wireFilter.reset();
        deskEq.reset();
        dcBlocker.reset();
        noiseGen.setSeed(0x9095D1);
    }

    void trigger(float newVelocity, bool isAlt = false) noexcept
    {
        if (newVelocity <= 0.0001f)
            return;

        velocity = std::clamp(newVelocity, 0.01f, 1.0f);
        active = true;

        // Reset triangle VCO phases to positive zero-crossing on strike
        phase1 = 0.05f;
        phase2 = 0.15f;

        // Pitch envelope for the stick impact crack
        pitchEnv = 1.0f;

        bodyAmpEnv = velocity;
        wireAmpEnv = velocity;
        slewedEnv = 0.0f;

        // Beater impact pulse
        stickClick = 0.65f * velocity;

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
     * @param tune      Pitch shift factor [-1.0, 1.0] (default 0.0 = nominal 909 pitch)
     * @param attack    Attack rise time [0.0, 1.0] (0.0 = instant crack, 1.0 = soft swell)
     * @param decayMs   Decay time scaling in milliseconds
     * @param tone      909 Hardware Spec: Controls the decay duration of the noise wires
     * @param snappy    909 Hardware Spec: Controls the volume/gain of the noise wires
     * @param isAlt     False = Clean Studio 909 Snare, True = 90s Overdriven Desk Snare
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
        // 1. TUNE SCALING & PITCH ENVELOPE
        // =====================================================================
        const float semitones = (std::abs(tune) > 1.05f) ? tune : (tune * 12.0f);
        const float pitchRatio = std::pow(2.0f, std::clamp(semitones, -24.0f, 24.0f) / 12.0f);

        // Fast pitch kick envelope (~16ms T60) for the drumstick crack
        const float pitchCoeff = std::exp(kLn001 / (0.016f * sampleRate));
        pitchEnv = Dsp::flushDenormal(pitchEnv * pitchCoeff);

        const float pitchMod = 1.0f + (pitchEnv * 0.40f);

        // Frequencies of VCO-1 (~185 Hz) and VCO-2 (~315 Hz)
        const float fLow  = std::clamp(185.0f * pitchRatio * pitchMod, 40.0f, sampleRate * 0.45f);
        const float fHigh = std::clamp(315.0f * pitchRatio * pitchMod, 60.0f, sampleRate * 0.45f);

        // =====================================================================
        // 2. DUAL TRIANGLE WAVE VCOs (ROLAND 909 HARDWARE SPEC)
        // =====================================================================
        // Advance phases
        phase1 += fLow * invSampleRate;
        if (phase1 >= 1.0f)
            phase1 -= 1.0f;

        phase2 += fHigh * invSampleRate;
        if (phase2 >= 1.0f)
            phase2 -= 1.0f;

        // Pure analog triangle waves: mathematically impossible to blow up
        const float tri1 = (phase1 < 0.5f) ? (4.0f * phase1 - 1.0f) : (3.0f - 4.0f * phase1);
        const float tri2 = (phase2 < 0.5f) ? (4.0f * phase2 - 1.0f) : (3.0f - 4.0f * phase2);

        // Soften slightly with diode saturation (matching the 909's waveshaper)
        const float shapedVco1 = Dsp::fastTanh(tri1 * 1.35f);
        const float shapedVco2 = Dsp::fastTanh(tri2 * 1.35f);
        const float drumHeadTone = (shapedVco1 * 0.60f) + (shapedVco2 * 0.40f);

        // Body VCA envelope (~135ms T60)
        const float bodyDecayCoeff = std::exp(kLn001 / (0.135f * sampleRate));
        bodyAmpEnv = Dsp::flushDenormal(bodyAmpEnv * bodyDecayCoeff);
        const float bodySound = drumHeadTone * bodyAmpEnv;

        // Stick click pulse (~2.5ms)
        const float clickCoeff = std::exp(kLn001 / (0.0025f * sampleRate));
        stickClick = Dsp::flushDenormal(stickClick * clickCoeff);

        // =====================================================================
        // 3. SNAPPY NOISE WIRE CIRCUIT (TONE = LENGTH, SNAPPY = GAIN)
        // =====================================================================
        const float clampedTone = std::clamp(tone, 0.0f, 1.0f);
        const float clampedSnappy = std::clamp(snappy, 0.0f, 1.0f);

        // In the TR-909, TONE controls the decay duration of the noise wires!
        const float baseWireDecay = 0.090f + (clampedTone * 0.380f); // 90ms to 470ms
        const float wireT60 = std::clamp(decayMs * (baseWireDecay / 200.0f), 0.080f, 0.650f);
        const float wireDecayCoeff = std::exp(kLn001 / (wireT60 * sampleRate));
        wireAmpEnv = Dsp::flushDenormal(wireAmpEnv * wireDecayCoeff);

        // Bandpass filter shaping the noise wires around 2.2 kHz - 3.8 kHz
        const float wireCutoff = std::clamp(2200.0f + clampedTone * 1400.0f, 1600.0f, 5000.0f);
        const float rawNoise = noiseGen.nextFloat();
        float noiseLp = 0.0f, noiseBp = 0.0f, noiseHp = 0.0f;
        wireFilter.process(rawNoise, wireCutoff, 1.6f, sampleRate, noiseLp, noiseBp, noiseHp);

        // In the TR-909, SNAPPY directly controls the volume of the noise wires!
        const float shapedNoise = (noiseBp * 1.1f) + (noiseHp * 0.25f);
        const float wireGain = clampedSnappy * 1.45f;
        const float wireSound = shapedNoise * wireAmpEnv * wireGain;

        // =====================================================================
        // 4. MIX & ATTACK SLEW
        // =====================================================================
        const float rawSnare = (bodySound * 1.15f) + wireSound + (stickClick * 0.22f);

        // Continuous attack slew (0ms sharp crack to 35ms soft swell)
        const float attackNorm = std::clamp(attack, 0.0f, 1.0f);
        if (attackNorm <= 0.001f)
        {
            slewedEnv = std::max(bodyAmpEnv, wireAmpEnv);
        }
        else
        {
            const float attackTime = 0.0001f + 0.035f * (attackNorm * attackNorm);
            const float attackCoeff = std::exp(-invSampleRate / attackTime);
            slewedEnv = attackCoeff * slewedEnv + (1.0f - attackCoeff) * std::max(bodyAmpEnv, wireAmpEnv);
            slewedEnv = Dsp::flushDenormal(slewedEnv);
        }

        if (bodyAmpEnv < 1.0e-5f && wireAmpEnv < 1.0e-5f && slewedEnv < 1.0e-5f)
        {
            active = false;
            slewedEnv = 0.0f;
            return 0.0f;
        }

        float voiceSample = 0.0f;

        // =====================================================================
        // 5. CLEAN 909 VS 90s HARDCORE DESK OVERDRIVE
        // =====================================================================
        if (!isAlt)
        {
            // --- CLEAN STUDIO 909 SNARE ---
            const float saturated = Dsp::fastTanh(rawSnare * 1.40f);
            voiceSample = saturated * 0.60f; // Clean, punchy mix level
        }
        else
        {
            // --- 90s HARDCORE DESK OVERDRIVE (MACKIE CR-1604 / BOSS BX) ---
            // Step A: Preamp Drive
            const float drive = 2.4f + (clampedSnappy * 2.2f);
            const float overdriven = rawSnare * drive;

            // Step B: Asymmetric Op-Amp Rail Slicing
            float clipped = 0.0f;
            if (overdriven > 0.95f)
                clipped = 0.95f + 0.05f * Dsp::fastTanh((overdriven - 0.95f) * 2.0f);
            else if (overdriven < -0.80f)
                clipped = -0.80f + 0.08f * Dsp::fastTanh((overdriven + 0.80f) * 1.5f);
            else
                clipped = overdriven;

            // Step C: Desk Low-Mid Punch Boost (@ 220 Hz)
            float eqLp = 0.0f, eqBp = 0.0f, eqHp = 0.0f;
            deskEq.process(clipped, 220.0f, 1.1f, sampleRate, eqLp, eqBp, eqHp);
            const float punchySnare = clipped + (eqBp * 0.85f);

            voiceSample = Dsp::fastTanh(punchySnare * 1.15f) * 0.58f;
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

    float sampleRate    { 44100.0f };
    float invSampleRate { 1.0f / 44100.0f };
    bool  active        { false };
    float velocity      { 0.0f };

    // Triangle VCO phases (VCO-1 and VCO-2)
    float phase1        { 0.0f };
    float phase2        { 0.0f };

    // Envelopes
    float pitchEnv      { 0.0f };
    float bodyAmpEnv    { 0.0f };
    float wireAmpEnv    { 0.0f };
    float slewedEnv     { 0.0f };
    float stickClick    { 0.0f };

    // DSP components from DspUtils.h
    Dsp::FastNoise      noiseGen;
    Dsp::DcBlocker      dcBlocker;
    StateVariableFilter wireFilter;
    StateVariableFilter deskEq;
};

} // namespace SimpleX0X