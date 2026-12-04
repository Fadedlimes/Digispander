#pragma once

#include <cmath>
#include <algorithm>
#include "DspUtils.h"

namespace SimpleX0X
{

/**
 * @class Engine909_Tom
 * @brief Authentic physical circuit model of the Roland TR-909 Analog Toms
 *        (Low, Mid, and High Toms).
 *
 * Physical Circuit Modeling:
 * - Active Bridged-T Resonant Tank (Roland U11A Op-Amp Topology): Replaces
 *   synthetic digital oscillators with an impulse-excited physical drumhead
 *   circuit that has genuine acoustic momentum, inertia, and wood resonance.
 * - Non-Linear Diode Feedback Loop: Models the 909's feedback diodes (D44, D41, D34)
 *   that shape the strike into a warm, hollow acoustic wave with zero digital sterile tone.
 * - Coupled Drumhead Beating: Dual interacting resonant modes (fundamental +
 *   resonant bottom head ~1.45x) that create the genuine hollow "balloon" bounce.
 * - Three Tuned Voice Models:
 *     * Low Tom:  Fundamental ~72 Hz,  Resonant Mode ~105 Hz.
 *     * Mid Tom:  Fundamental ~108 Hz, Resonant Mode ~156 Hz.
 *     * High Tom: Fundamental ~158 Hz, Resonant Mode ~230 Hz.
 * - ALT Mode: 90s Rave / Acid Laser-Toms with extended pitch plunge and VCA drive.
 */
class Engine909_Tom
{
public:
    enum class TomModel
    {
        Low,
        Mid,
        High
    };

    Engine909_Tom() noexcept
    {
        reset();
    }

    ~Engine909_Tom() noexcept = default;

    //==========================================================================
    void prepare(double newSampleRate, TomModel model = TomModel::Low) noexcept
    {
        sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
        invSampleRate = 1.0f / sampleRate;
        tomModel = model;

        headTank.reset();
        shellTank.reset();
        dcBlocker.prepare(sampleRate);

        reset();
    }

    void setModel(TomModel model) noexcept
    {
        tomModel = model;
    }

    void reset() noexcept
    {
        active = false;
        velocity = 0.0f;

        pitchEnv = 0.0f;
        ampEnv = 0.0f;
        slewedAmpEnv = 0.0f;
        malletPulse = 0.0f;

        headTank.reset();
        shellTank.reset();
        dcBlocker.reset();
    }

    void trigger(float newVelocity, bool isAlt = false) noexcept
    {
        if (newVelocity <= 0.0001f)
            return;

        velocity = std::clamp(newVelocity, 0.01f, 1.0f);
        active = true;

        // Physical impulse shock into the dual resonant tanks
        const float strikeImpulse = velocity * 1.8f;
        headTank.trigger(strikeImpulse);
        shellTank.trigger(strikeImpulse * 0.75f);

        pitchEnv = 1.0f;
        ampEnv = velocity;
        slewedAmpEnv = 0.0f;

        // Wooden mallet beater strike
        malletPulse = 0.65f * velocity;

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
     * @param attack    Attack rise time [0.0, 1.0] (0.0 = sharp mallet, 1.0 = soft swell)
     * @param decayMs   Decay time in milliseconds (controls resonant tank damping)
     * @param tone      Cavity tone balance between batter head and resonant shell [0.0, 1.0]
     * @param punch     Pitch sweep depth & feedback drive [0.0, 1.0]
     * @param isAlt     False = Classic 909 Balloon Tom, True = 90s Rave Laser Tom
     * @return Mono audio sample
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
        // 1. DYNAMIC TUNE & PHYSICAL DRUMHEAD PITCH RELAXATION
        // =====================================================================
        const float semitones = (std::abs(tune) > 1.05f) ? tune : (tune * 12.0f);
        const float pitchRatio = std::pow(2.0f, std::clamp(semitones, -24.0f, 24.0f) / 12.0f);

        float basePitch = 108.0f;
        float sweepDepth = 75.0f;
        float defaultDecay = 0.340f;
        float tankQ = 9.5f;

        switch (tomModel)
        {
            case TomModel::Low:
                basePitch    = 72.0f;
                sweepDepth   = 55.0f;
                defaultDecay = 0.420f;
                tankQ        = 10.5f;
                break;
            case TomModel::Mid:
                basePitch    = 108.0f;
                sweepDepth   = 75.0f;
                defaultDecay = 0.340f;
                tankQ        = 9.5f;
                break;
            case TomModel::High:
                basePitch    = 158.0f;
                sweepDepth   = 95.0f;
                defaultDecay = 0.280f;
                tankQ        = 8.5f;
                break;
        }

        // Drumhead tension relaxation envelope (~70ms T60)
        const float pitchCoeff = std::exp(kLn001 / (0.070f * sampleRate));
        pitchEnv = Dsp::flushDenormal(pitchEnv * pitchCoeff);

        const float clampedPunch = std::clamp(punch, 0.0f, 1.0f);
        const float altMultiplier = isAlt ? 1.80f : 1.0f;
        const float totalSweep = sweepDepth * pitchRatio * (1.0f + 0.35f * clampedPunch) * altMultiplier;

        // Batter head frequency (fHead)
        const float fHead = std::clamp((basePitch * pitchRatio) + (pitchEnv * totalSweep), 20.0f, sampleRate * 0.45f);

        // Resonant bottom head frequency (fShell ~1.45x fHead)
        const float fShell = std::clamp(fHead * 1.455f, 30.0f, sampleRate * 0.45f);

        // =====================================================================
        // 2. ACTIVE BRIDGED-T RESONANT TANKS WITH DIODE FEEDBACK
        // =====================================================================
        // Damping Q dynamically scales with the DECAY knob
        const float decayScale = std::clamp(decayMs / 200.0f, 0.4f, 2.5f);
        const float activeQ = tankQ * decayScale;

        // Process batter head resonant tank (main low thump)
        const float headSignal = headTank.process(fHead, activeQ, sampleRate);

        // Process resonant bottom head tank (hollow balloon overtone, slightly faster damping)
        const float shellSignal = shellTank.process(fShell, activeQ * 0.65f, sampleRate);

        // Tone balances the hollow cavity vs the deep batter thump
        const float clampedTone = std::clamp(tone, 0.0f, 1.0f);
        const float headWeight  = 1.1f - 0.4f * clampedTone;
        const float shellWeight = 0.3f + 0.6f * clampedTone;

        // Coupled drumhead vibration
        const float resonantDrum = (headSignal * headWeight) + (shellSignal * shellWeight);

        // =====================================================================
        // 3. WOODEN BEATER MALLET IMPULSE
        // =====================================================================
        const float clickCoeff = std::exp(kLn001 / (0.0035f * sampleRate));
        malletPulse = Dsp::flushDenormal(malletPulse * clickCoeff);
        const float malletStrike = malletPulse * 0.28f;

        // =====================================================================
        // 4. AMPLITUDE ENVELOPE & SLEW
        // =====================================================================
        const float decayT60 = std::clamp(decayMs * (defaultDecay / 200.0f), 0.120f, 1.200f);
        const float ampDecayCoeff = std::exp(kLn001 / (decayT60 * sampleRate));
        ampEnv = Dsp::flushDenormal(ampEnv * ampDecayCoeff);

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

        // Combine physical drum body + mallet strike
        const float clickMix = (attackNorm <= 0.05f) ? malletStrike : 0.0f;
        const float rawTom = (resonantDrum * slewedAmpEnv) + clickMix;

        float voiceSample = 0.0f;

        // =====================================================================
        // 5. CLEAN VS 90s RAVE / ACID OVERDRIVE
        // =====================================================================
        if (!isAlt)
        {
            // --- CLEAN 909 TOM ---
            const float drive = 1.0f + 0.25f * clampedPunch;
            const float saturated = Dsp::fastTanh(rawTom * drive * 1.35f);
            voiceSample = saturated * 0.65f; // Full acoustic mix level
        }
        else
        {
            // --- 90s RAVE / ACID OVERDRIVEN TOM ---
            const float drive = 2.4f + 2.0f * clampedPunch;
            const float overdriven = rawTom * drive;
            const float saturated = Dsp::fastTanh(overdriven * 1.35f);
            voiceSample = saturated * 0.60f;
        }

        return dcBlocker.process(voiceSample);
    }

private:
    //==========================================================================
    /**
     * Discrete Active Bridged-T Resonant Tank with Non-Linear Diode Damping
     * Emulates the physical mass-spring motion and diode feedback of the TR-909 toms.
     */
    struct BridgedTTank
    {
        float s1 = 0.0f;
        float s2 = 0.0f;

        void reset() noexcept
        {
            s1 = 0.0f;
            s2 = 0.0f;
        }

        void trigger(float impulse) noexcept
        {
            // Physical mallet displacement into the capacitor state
            s1 += impulse;
        }

        [[nodiscard]] float process(float freqHz, float q, float fs) noexcept
        {
            const float w = Dsp::kPi * std::clamp(freqHz, 15.0f, fs * 0.45f) / fs;
            const float g = std::tan(w);
            const float damping = 1.0f / std::max(0.5f, q);
            const float denom = 1.0f / (1.0f + g * (g + damping));

            // State-variable tank computation
            const float bp = (g * s1 - s2) * denom;
            const float lp = s2 + g * bp;

            // Non-linear diode damping in the analog feedback path (prevents sterile sines!)
            const float feedback = 2.0f * (s1 - bp * damping - lp) - s1;
            s1 = Dsp::flushDenormal(Dsp::fastTanh(feedback * 1.15f));
            s2 = Dsp::flushDenormal(lp + g * bp);

            // Normalized acoustic voltage output
            return (bp / (g + 0.008f));
        }
    };

    float sampleRate    { 44100.0f };
    float invSampleRate { 1.0f / 44100.0f };
    bool  active        { false };
    float velocity      { 0.0f };

    TomModel tomModel   { TomModel::Low };

    // Envelopes
    float pitchEnv      { 0.0f };
    float ampEnv        { 0.0f };
    float slewedAmpEnv  { 0.0f };
    float malletPulse   { 0.0f };

    // DSP components from DspUtils.h
    Dsp::DcBlocker dcBlocker;
    BridgedTTank   headTank;
    BridgedTTank   shellTank;
};

} // namespace SimpleX0X