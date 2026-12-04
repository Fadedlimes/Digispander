#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DspUtils.h"

namespace SimpleX0X
{
    class Engine808_RimClaves
    {
    public:
        Engine808_RimClaves() noexcept = default;

        void prepare(double sampleRate) noexcept
        {
            fs = (sampleRate > 1000.0) ? static_cast<float>(sampleRate) : 44100.0f;
            invFs = 1.0f / fs;

            // 4ms micro-crossfade for click-free rolls and mode switches
            fadeSpeed = 1.0f / (0.004f * fs);

            // Fast stick impact noise punch decay (~2.5ms)
            punchDecayCoeff = std::exp(-1.0f / (0.0025f * fs));

            // High-pass filter at 280 Hz to remove muddy sub frequencies
            const float hpCutoff = 280.0f;
            hpR = static_cast<float>(1.0 - (Dsp::kTwoPi * hpCutoff * invFs));

            noiseGen.setSeed(0x43892157);
            reset();
        }

        void reset() noexcept
        {
            for (auto& v : voices)
                v.reset();

            currentVoice = 0;
            toneLpState = 0.0f;
            hpX1 = hpY1 = 0.0f;
            active = false;
        }

        /** Excite the resonators.
            isClaves: Selects Claves mode (true) or Rimshot mode (false) */
        void trigger(float velocity, bool isClaves = false) noexcept
        {
            const float vel = std::clamp(velocity, 0.01f, 1.0f);

            currentVoice = 1 - currentVoice;
            auto& v = voices[static_cast<size_t>(currentVoice)];

            if (isClaves)
            {
                // Claves: single high-Q 2450 Hz Bridged-T resonator
                const float omegaCl = Dsp::kTwoPi * 2450.0f * invFs;
                v.y1_high = 0.75f * vel * std::sin(omegaCl);
                v.y2_high = 0.0f;
                v.y1_low  = 0.0f;
                v.y2_low  = 0.0f;
            }
            else
            {
                // Rimshot: Harmonically locked dual-resonator
                // Fundamental at 455 Hz, Harmonic exactly at 4x (1820 Hz)
                const float omegaRsLow  = Dsp::kTwoPi * 455.0f  * invFs;
                const float omegaRsHigh = Dsp::kTwoPi * 1820.0f * invFs; 

                // Low 455 Hz hollow tube body
                v.y1_low  = 0.45f * vel * std::sin(omegaRsLow);
                v.y2_low  = 0.0f;

                // High 1.82 kHz snap (Dominant crack)
                v.y1_high = 0.65f * vel * std::sin(omegaRsHigh);
                v.y2_high = 0.0f;
            }

            v.punchEnv  = vel;
            v.vcaEnv    = vel;
            v.attEnv    = 0.0f;
            v.fadeGain  = 1.0f;
            v.isClaves  = isClaves;
            v.active    = true;

            active = true;
        }

        /** Render a single audio sample.
            tuneSemi: Semitone offset (-12 to +12 st)
            attackKnob: 0.0 (Left: 0ms, hardest hit) -> 1.0 (Right: 35ms, soft swell)
            decayMs: Gate decay time (15ms to 80ms)
            tone: 0.0 (dark woody thud) to 1.0 (bright crisp snap)
            punch: Stick impact noise bite
            isClaves: Real-time selector switch (Rimshot vs Claves) */
        [[nodiscard]] inline float processSample(float tuneSemi, float attackKnob, float decayMs, float tone, float punch, bool isClaves = false) noexcept
        {
            if (!active)
                return 0.0f;

            // 1. ADSR Attack Rise Time (Left: 0ms -> Right: 35ms)
            const float clampedAttack = std::clamp(attackKnob, 0.0f, 1.0f);
            const float attackRiseMs = std::pow(clampedAttack, 1.5f) * 35.0f;
            const float attAlpha = (attackRiseMs < 0.2f) ? 1.0f : (1.0f - std::exp(-1.0f / (attackRiseMs * 0.001f * fs)));

            const float clampedPunch = std::clamp(punch, 0.0f, 1.0f);
            const float clampedDecay = std::clamp(decayMs, 15.0f, 80.0f);
            const float decaySec = clampedDecay * 0.001f;

            // Tight VCA envelope decay (~25ms total duration)
            const float vcaTau = decaySec * 0.28f;
            const float vcaDecayCoeff = std::clamp(std::exp(-1.0f / (vcaTau * fs)), 0.700f, 0.9980f);

            const float pitchRatio = std::pow(2.0f, tuneSemi / 12.0f);

            float outSample = 0.0f;
            bool anyVoiceActive = false;

            for (size_t i = 0; i < 2; ++i)
            {
                auto& v = voices[i];
                if (v.active)
                {
                    anyVoiceActive = true;
                    const bool voiceClaves = v.isClaves || isClaves;

                    float voiceSig = 0.0f;

                    if (voiceClaves)
                    {
                        // -----------------------------------------------------
                        // Claves Synthesis (Single high-Q 2450 Hz Bridged-T)
                        // -----------------------------------------------------
                        const float fCl = std::clamp(2450.0f * pitchRatio, 600.0f, 6500.0f);
                        const float omegaCl = Dsp::kTwoPi * fCl * invFs;
                        const float cosCl = std::cos(omegaCl);

                        const float tauCl = decaySec * 0.40f;
                        const float dampingCl = std::clamp(std::exp(-1.0f / (tauCl * fs)), 0.880f, 0.9995f);

                        const float y0 = dampingCl * (2.0f * cosCl * v.y1_high - dampingCl * v.y2_high);
                        v.y2_high = v.y1_high;
                        v.y1_high = Dsp::flushDenormal(y0);

                        voiceSig = y0 * v.vcaEnv;
                        v.vcaEnv = Dsp::flushDenormal(v.vcaEnv * vcaDecayCoeff);

                        if (v.vcaEnv < 1.0e-5f)
                            v.active = false;
                    }
                    else
                    {
                        // -----------------------------------------------------
                        // Rimshot Synthesis: Harmonically Locked (455 Hz & 1820 Hz)
                        // -----------------------------------------------------
                        const float fLow  = std::clamp(455.0f * pitchRatio, 150.0f, 1500.0f);
                        const float fHigh = std::clamp(fLow * 4.0f, 600.0f, 6000.0f); // Exactly 4th harmonic!

                        const float omegaLow  = Dsp::kTwoPi * fLow  * invFs;
                        const float omegaHigh = Dsp::kTwoPi * fHigh * invFs;
                        const float cosLow    = std::cos(omegaLow);
                        const float cosHigh   = std::cos(omegaHigh);

                        // Damping
                        const float tauLow  = 0.022f;
                        const float tauHigh = 0.018f;
                        const float dampingLow  = std::clamp(std::exp(-1.0f / (tauLow  * fs)), 0.840f, 0.9970f);
                        const float dampingHigh = std::clamp(std::exp(-1.0f / (tauHigh * fs)), 0.820f, 0.9960f);

                        // Low 455 Hz oscillator
                        const float y0_low = dampingLow * (2.0f * cosLow * v.y1_low - dampingLow * v.y2_low);
                        v.y2_low = v.y1_low;
                        v.y1_low = Dsp::flushDenormal(y0_low);

                        // High 1820 Hz oscillator
                        const float y0_high = dampingHigh * (2.0f * cosHigh * v.y1_high - dampingHigh * v.y2_high);
                        v.y2_high = v.y1_high;
                        v.y1_high = Dsp::flushDenormal(y0_high);

                        // Half-wave rectify the fundamental to generate the full harmonic series (2nd, 3rd, 4th, 5th...)
                        // This produces the dense ladder of peaks seen in the authentic 808 spectrum
                        const float rectLow = std::max(0.0f, y0_low);
                        const float woodBody = 0.45f * y0_low + 0.55f * rectLow;

                        // Mix the fundamental wood body with the 4th harmonic snap
                        const float sumResonators = (woodBody * 0.60f) + (y0_high * 0.40f);

                        // Stick impact (broadband noise burst decaying in ~2.5ms)
                        float stickPunch = 0.0f;
                        if (clampedPunch > 0.01f && v.punchEnv > 1.0e-4f)
                        {
                            const float noise = noiseGen.nextFloat();
                            stickPunch = noise * v.punchEnv * (clampedPunch * 0.28f);
                            v.punchEnv = Dsp::flushDenormal(v.punchEnv * punchDecayCoeff);
                        }

                        const float rawSum = sumResonators + stickPunch;

                        // Gated by fast discrete VCA envelope (tight 26ms "tock")
                        voiceSig = rawSum * v.vcaEnv;
                        v.vcaEnv = Dsp::flushDenormal(v.vcaEnv * vcaDecayCoeff);

                        if (v.vcaEnv < 1.0e-5f)
                            v.active = false;
                    }

                    // Attack softening envelope (0ms -> 35ms)
                    if (attAlpha >= 1.0f)
                    {
                        v.attEnv = 1.0f;
                    }
                    else
                    {
                        v.attEnv = Dsp::flushDenormal(v.attEnv + attAlpha * (1.0f - v.attEnv));
                        voiceSig *= v.attEnv;
                    }

                    // Micro-fade previous voice out smoothly upon retrigger
                    if (static_cast<int>(i) != currentVoice)
                    {
                        v.fadeGain -= fadeSpeed;
                        if (v.fadeGain <= 0.0f)
                        {
                            v.active = false;
                            v.fadeGain = 0.0f;
                        }
                    }

                    outSample += voiceSig * v.fadeGain;
                }
            }

            // 2. High-Pass Filter at 280 Hz (removes sub thump, tightens the sound)
            const float hpFiltered = outSample - hpX1 + hpR * hpY1;
            hpX1 = outSample;
            hpY1 = Dsp::flushDenormal(hpFiltered);

            // 3. Headroom scaling (Sits punchily at -3.5 dBFS)
            const float scaled = hpY1 / (1.0f + 0.12f * std::abs(hpY1));

            // 4. Tone Low-Pass Filter (1500 Hz to 12500 Hz)
            const float clampedTone = std::clamp(tone, 0.0f, 1.0f);
            const float toneCutoff = 1500.0f + std::pow(clampedTone, 1.5f) * 11000.0f;
            const float toneAlpha = std::clamp(Dsp::kTwoPi * toneCutoff * invFs, 0.01f, 0.98f);

            toneLpState = Dsp::flushDenormal(toneLpState + toneAlpha * (scaled - toneLpState));

            if (!anyVoiceActive)
            {
                reset();
                return 0.0f;
            }

            return toneLpState;
        }

        [[nodiscard]] bool isActive() const noexcept { return active; }

    private:
        struct RimClavesSubVoice
        {
            float y1_high  { 0.0f };
            float y2_high  { 0.0f };
            float y1_low   { 0.0f };
            float y2_low   { 0.0f };
            float y1_cl    { 0.0f };
            float y2_cl    { 0.0f };
            float punchEnv { 0.0f };
            float vcaEnv   { 0.0f };
            float attEnv   { 0.0f };
            float fadeGain { 0.0f };
            bool  isClaves { false };
            bool  active   { false };

            void reset() noexcept
            {
                y1_high  = 0.0f;
                y2_high  = 0.0f;
                y1_low   = 0.0f;
                y2_low   = 0.0f;
                y1_cl    = 0.0f;
                y2_cl    = 0.0f;
                punchEnv = 0.0f;
                vcaEnv   = 0.0f;
                attEnv   = 0.0f;
                fadeGain = 0.0f;
                isClaves = false;
                active   = false;
            }
        };

        float fs              { 44100.0f };
        float invFs           { 1.0f / 44100.0f };
        float fadeSpeed       { 0.01f };
        float punchDecayCoeff { 0.0f };

        // 280 Hz high-pass filter state
        float hpR       { 0.95f };
        float hpX1      { 0.0f };
        float hpY1      { 0.0f };

        // Deterministic noise generator for stick friction
        Dsp::FastNoise noiseGen;

        std::array<RimClavesSubVoice, 2> voices {};
        int currentVoice { 0 };

        float toneLpState { 0.0f };

        bool active { false };
    };
} // namespace SimpleX0X