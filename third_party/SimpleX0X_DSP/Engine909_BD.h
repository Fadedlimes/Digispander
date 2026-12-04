#pragma once

#include <cmath>
#include <algorithm>
#include "DspUtils.h"

namespace SimpleX0X
{

/**
 * @class Engine909_BD
 * @brief Discrete circuit model of the Roland TR-909 Bass Drum with
 *        Mackie CR-1604 / Boss BX analog mixer desk overdrive.
 *
 * Circuit Calibration:
 * - Proportional Dual-Stage Pitch Sweep: Smooth continuous curve fusing the
 *   beater punch and sub fundamental without sharp 90-degree right angles.
 * - Calibrated Drumhead Air Breath (-42 dBFS): Dropped by 20 dB to sit as a
 *   faint, subtle acoustic whisper that fills the void without blazing the spectrogram.
 * - Dynamic Continuous TUNE: Proportional scaling across a full 2-octave range.
 * - 90s Gabber Desk Overdrive: Exponential preamp drive (0% to 100%) with
 *   hard op-amp rail slicing and post-distortion 3-band console EQ.
 */
class Engine909_BD
{
public:
    Engine909_BD() noexcept
    {
        reset();
    }

    ~Engine909_BD() noexcept = default;

    //==========================================================================
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
        invSampleRate = 1.0f / sampleRate;

        airFilter.reset();
        deskMidEq.reset();
        deskLowShelf.reset();
        dcBlocker.prepare(sampleRate);

        reset();
    }

    void reset() noexcept
    {
        active = false;
        velocity = 0.0f;

        oscPhase = 0.0f;

        pitchEnv = 0.0f;
        ampEnv = 0.0f;
        slewedAmpEnv = 0.0f;
        clickPulse = 0.0f;
        airBloomEnv = 0.0f;

        dynamicBias = 0.0f;

        airFilter.reset();
        deskMidEq.reset();
        deskLowShelf.reset();
        dcBlocker.reset();
        noiseGen.setSeed(0x909B1D);
    }

    void trigger(float newVelocity, bool isAlt = false) noexcept
    {
        if (newVelocity <= 0.0001f)
            return;

        velocity = std::clamp(newVelocity, 0.01f, 1.0f);
        active = true;

        // Reset phase to catch the initial positive wavefront
        oscPhase = 0.08f;

        pitchEnv = 1.0f;
        ampEnv = velocity;
        slewedAmpEnv = 0.0f;

        // Front-end beater strike impulse
        clickPulse = 0.75f * velocity;

        // Air bloom starts at zero (silent on attack, no ghost snare!)
        airBloomEnv = 0.0f;

        dynamicBias = 0.0f;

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
        if (!active && slewedAmpEnv < 1.0e-5f)
            return 0.0f;

        constexpr float kLn001 = -6.907755f; // -60dB decay constant

        // =====================================================================
        // 1. DYNAMIC CONTINUOUS TUNE & SMOOTH PITCH CONTOUR
        // =====================================================================
        const float semitones = (std::abs(tune) > 1.05f) ? tune : (tune * 12.0f);
        const float pitchRatio = std::pow(2.0f, std::clamp(semitones, -24.0f, 24.0f) / 12.0f);

        // Base fundamental frequency smoothly scaled by tuning (~36 Hz to ~85 Hz)
        const float baseFreq = 50.0f * pitchRatio;

        // Smooth 36ms pitch envelope: creates a continuous curve on the spectrogram
        const float pitchCoeff = std::exp(kLn001 / (0.036f * sampleRate));
        pitchEnv = Dsp::flushDenormal(pitchEnv * pitchCoeff);

        const float clampedPunch = std::clamp(punch, 0.0f, 1.0f);
        const float sweepDepth = 250.0f * pitchRatio * (1.0f + 0.3f * clampedPunch);
        const float currentFreq = std::clamp(baseFreq + (pitchEnv * sweepDepth), 20.0f, sampleRate * 0.45f);

        // Advance VCO phase
        oscPhase += currentFreq * invSampleRate;
        if (oscPhase >= 1.0f)
            oscPhase -= 1.0f;

        // Asymmetric 909 VCO core with 2nd and 3rd harmonics
        const float rawTri = (oscPhase < 0.5f) ? (4.0f * oscPhase - 1.0f) : (3.0f - 4.0f * oscPhase);
        const float shapedSine = Dsp::fastTanh(rawTri * 1.75f);
        const float asymmetricVco = shapedSine + (0.16f * shapedSine * shapedSine);

        // Transient beater strike click (~2.4ms)
        const float clickCoeff = std::exp(kLn001 / (0.0024f * sampleRate));
        clickPulse = Dsp::flushDenormal(clickPulse * clickCoeff);
        const float clickSound = clickPulse * 0.30f;

        // =====================================================================
        // 2. AMPLITUDE ENVELOPE & CALIBRATED AIR BREATH
        // =====================================================================
        const float decayMultiplier = isAlt ? 0.0025f : 0.0018f;
        const float minDecay = isAlt ? 0.160f : 0.110f;
        const float decayT60 = std::clamp(decayMs * decayMultiplier, minDecay, 1.200f);
        const float ampDecayCoeff = std::exp(kLn001 / (decayT60 * sampleRate));
        ampEnv = Dsp::flushDenormal(ampEnv * ampDecayCoeff);

        // Continuous attack slew
        const float attackNorm = std::clamp(attack, 0.0f, 1.0f);
        if (attackNorm <= 0.001f)
        {
            slewedAmpEnv = ampEnv;
        }
        else
        {
            const float attackTime = 0.0001f + 0.035f * (attackNorm * attackNorm);
            const float attackCoeff = std::exp(-invSampleRate / attackTime);
            slewedAmpEnv = attackCoeff * slewedAmpEnv + (1.0f - attackCoeff) * ampEnv;
            slewedAmpEnv = Dsp::flushDenormal(slewedAmpEnv);
        }

        if (ampEnv < 1.0e-5f && slewedAmpEnv < 1.0e-5f)
        {
            active = false;
            slewedAmpEnv = 0.0f;
            return 0.0f;
        }

        // --- Calibrated Drumhead Air Whisper (-42 dBFS) ---
        // Rises softly over 25ms (silent on impact) and sits at -42dB below the sub
        float tailAir = 0.0f;
        const float clampedTone = std::clamp(tone, 0.0f, 1.0f);

        if (!isAlt)
        {
            const float airRiseCoeff = std::exp(kLn001 / (0.025f * sampleRate));
            airBloomEnv = Dsp::flushDenormal(airBloomEnv + (1.0f - airRiseCoeff) * (1.0f - airBloomEnv));
            const float airTailLevel = airBloomEnv * ampEnv;

            const float rawNoise = noiseGen.nextFloat();
            float airLp = 0.0f, airBp = 0.0f, airHp = 0.0f;
            // Warm 2.8 kHz bandpass with gentle rolloff
            airFilter.process(rawNoise, 2800.0f, 1.3f, sampleRate, airLp, airBp, airHp);

            // Calibrated level: 0.004 to 0.012 (averaging ~-42 dBFS)
            const float airScale = 0.004f + 0.008f * clampedTone;
            tailAir = airBp * airTailLevel * airScale;
        }

        // Combine VCO body + attack click + subtle air whisper
        const float clickMix = (attackNorm <= 0.05f) ? clickSound : 0.0f;
        const float rawKick = (asymmetricVco * slewedAmpEnv) + clickMix + tailAir;

        float voiceSample = 0.0f;

        // =====================================================================
        // 3. CLEAN 909 VS 90s GABBER DESK OVERDRIVE
        // =====================================================================
        if (!isAlt)
        {
            // --- CLEAN STUDIO 909 KICK ---
            const float drive = 1.0f + 0.35f * clampedPunch;
            const float saturated = Dsp::fastTanh(rawKick * drive * 1.45f);
            voiceSample = saturated * 0.62f;
        }
        else
        {
            // --- 90s GABBER MACKIE CR-1604 / BOSS DESK OVERDRIVE ---
            // Step A: Exponential Preamp Overdrive (Responsive from 0% to 100%)
            const float driveGain = 3.5f * std::pow(12.0f, clampedPunch);
            const float overdrivenInput = (rawKick * driveGain) + dynamicBias;

            // Step B: Hard Op-Amp Rail Slicing (Flat-Topped Square Wave Clipping)
            float hardClipped = 0.0f;
            if (overdrivenInput > 1.0f)
            {
                hardClipped = 1.0f - (0.035f / overdrivenInput);
            }
            else if (overdrivenInput < -0.85f)
            {
                hardClipped = -0.85f + (0.055f / (1.0f - overdrivenInput));
            }
            else
            {
                hardClipped = overdrivenInput;
            }

            // Step C: Dynamic Bias Sag (Sucking/Pumping sub decay)
            const float biasLeak = std::exp(kLn001 / (0.035f * sampleRate));
            dynamicBias = Dsp::flushDenormal((dynamicBias * biasLeak) - (hardClipped * 0.015f));

            // Step D: Post-Distortion 3-Band Desk EQ (No Formants / No "Donk")
            // 1. Low Shelf (@ 80 Hz): Sub rumble retention
            float lowLp = 0.0f, lowBp = 0.0f, lowHp = 0.0f;
            deskLowShelf.process(hardClipped, 80.0f, 0.707f, sampleRate, lowLp, lowBp, lowHp);
            const float subRumble = hardClipped + (lowLp * 1.6f);

            // 2. Wide Parametric Mid EQ (TONE): Smooth analog bell (Q ~0.85)
            const float midFreq = std::clamp(300.0f * std::pow(10.6f, clampedTone), 200.0f, 3800.0f);
            float midLp = 0.0f, midBp = 0.0f, midHp = 0.0f;
            deskMidEq.process(subRumble, midFreq, 0.85f, sampleRate, midLp, midBp, midHp);

            const float eqSculpted = subRumble + (midBp * (0.6f + 0.9f * clampedPunch));

            // Step E: Console Output Saturation
            const float consoleMaster = Dsp::fastTanh(eqSculpted * 0.85f);
            const float levelComp = 0.58f / (1.0f + 0.18f * clampedPunch);
            voiceSample = consoleMaster * levelComp;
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

    // Oscillator
    float oscPhase      { 0.0f };

    // Envelopes
    float pitchEnv      { 0.0f };
    float ampEnv        { 0.0f };
    float slewedAmpEnv  { 0.0f };
    float clickPulse    { 0.0f };
    float airBloomEnv   { 0.0f };

    // Dynamic DC bias sag
    float dynamicBias   { 0.0f };

    // DSP components from DspUtils.h
    Dsp::FastNoise      noiseGen;
    Dsp::DcBlocker      dcBlocker;
    StateVariableFilter airFilter;
    StateVariableFilter deskMidEq;
    StateVariableFilter deskLowShelf;
};

} // namespace SimpleX0X