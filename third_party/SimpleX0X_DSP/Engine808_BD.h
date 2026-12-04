#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DspUtils.h"

namespace SimpleX0X
{
    class Engine808_BD
    {
    public:
        Engine808_BD() noexcept = default;

        void prepare(double sampleRate) noexcept
        {
            fs = (sampleRate > 1000.0) ? static_cast<float>(sampleRate) : 44100.0f;
            invFs = 1.0f / fs;

            // Micro-crossfade speed: 4ms anti-click fade on retriggers
            fadeSpeed = 1.0f / (0.004f * fs);

            reset();
        }

        void reset() noexcept
        {
            for (auto& v : voices)
                v.reset();

            currentVoice = 0;
            toneLpState = 0.0f;
            active = false;
        }

        /** Excite the bridged-T circuit with dynamic velocity. */
        void trigger(float velocity) noexcept
        {
            const float vel = std::clamp(velocity, 0.01f, 1.0f);

            // Switch to alternate ping-pong voice for click-free micro-fade retriggering
            currentVoice = 1 - currentVoice;
            auto& newVoice = voices[static_cast<size_t>(currentVoice)];

            // Resonant scaling: calibrated to sit cleanly under 0 dBFS
            const float nominalFreq = 51.5f;
            const float omega0 = Dsp::kTwoPi * nominalFreq * invFs;
            const float targetPeak = 0.78f * vel;

            newVoice.y1 = targetPeak * std::sin(omega0);
            newVoice.y2 = 0.0f;
            newVoice.attEnv = 0.0f;
            newVoice.fadeGain = 1.0f;
            newVoice.active = true;

            active = true;
        }

        /** Render a single audio sample.
            tuneSemi: Semitone offset (-12 to +12 st, nominal base freq ~51.5 Hz / G#1)
            decayMs: Bridged-T resonance decay (60ms to 3500ms)
            tone: 0.0 (dark sub, 55 Hz cutoff) to 1.0 (bright, 3500 Hz cutoff)
            attackKnob: 0.0 (Left: 0ms, hardest punch) -> 1.0 (Right: 40ms, softest swell) */
        [[nodiscard]] inline float processSample(float tuneSemi, float decayMs, float tone, float attackKnob) noexcept
        {
            if (!active)
                return 0.0f;

            // 1. Resonant Frequency (Stable pitch matching passive 808 bridged-T)
            const float baseFreq = 51.5f * std::pow(2.0f, tuneSemi / 12.0f);
            const float currentFreq = std::clamp(baseFreq, 20.0f, 250.0f);

            // 2. Pure Bridged-T Damping Factor
            const float clampedDecay = std::clamp(decayMs, 60.0f, 3500.0f);
            const float tau = clampedDecay * 0.001f;
            const float damping = std::clamp(std::exp(-1.0f / (tau * fs)), 0.980f, 0.99996f);

            const float omega = Dsp::kTwoPi * currentFreq * invFs;
            const float cosOmega = std::cos(omega);

            // 3. Standard ADSR Attack Time Mapping:
            // Left  (0.0): 0 ms attack time -> Instantaneous, punchiest hit (attAlpha = 1.0)
            // Right (1.0): 40 ms attack time -> Softest, pillowy sub swell
            const float clampedAttack = std::clamp(attackKnob, 0.0f, 1.0f);
            const float attackRiseMs = std::pow(clampedAttack, 1.5f) * 40.0f;
            const float attAlpha = (attackRiseMs < 0.2f) ? 1.0f : (1.0f - std::exp(-1.0f / (attackRiseMs * 0.001f * fs)));

            // 4. Render Dual-Voice Crossfade Loop (100% click-free)
            float outSample = 0.0f;
            bool anyVoiceActive = false;

            for (size_t i = 0; i < 2; ++i)
            {
                auto& v = voices[i];
                if (v.active)
                {
                    anyVoiceActive = true;

                    // 2-pole resonant oscillation
                    const float y0 = damping * (2.0f * cosOmega * v.y1 - damping * v.y2);
                    v.y2 = v.y1;
                    v.y1 = Dsp::flushDenormal(y0);

                    float voiceSig = y0;

                    // Attack rise envelope (softens the onset as attack time increases)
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

                    if (std::abs(v.y1) < 1.0e-6f && std::abs(v.y2) < 1.0e-6f)
                    {
                        v.active = false;
                    }
                }
            }

            // 5. Mild Analog Saturation
            const float saturated = outSample / (1.0f + 0.15f * std::abs(outSample));

            // 6. Musical Tone Low-Pass Filter (55 Hz to 3500 Hz)
            const float clampedTone = std::clamp(tone, 0.0f, 1.0f);
            const float toneCutoff = 55.0f * std::pow(2.0f, clampedTone * 6.0f);
            const float toneAlpha = std::clamp(Dsp::kTwoPi * toneCutoff * invFs, 0.005f, 0.98f);

            toneLpState = Dsp::flushDenormal(toneLpState + toneAlpha * (saturated - toneLpState));

            if (!anyVoiceActive)
            {
                reset();
                return 0.0f;
            }

            return toneLpState;
        }

        [[nodiscard]] bool isActive() const noexcept { return active; }

    private:
        struct ResonatorSubVoice
        {
            float y1       { 0.0f };
            float y2       { 0.0f };
            float attEnv   { 0.0f };
            float fadeGain { 0.0f };
            bool  active   { false };

            void reset() noexcept
            {
                y1 = 0.0f;
                y2 = 0.0f;
                attEnv = 0.0f;
                fadeGain = 0.0f;
                active = false;
            }
        };

        float fs        { 44100.0f };
        float invFs     { 1.0f / 44100.0f };
        float fadeSpeed { 0.01f };

        // Dual voice ping-pong for seamless anti-click retriggers
        std::array<ResonatorSubVoice, 2> voices {};
        int currentVoice { 0 };

        // Tone filter
        float toneLpState { 0.0f };

        bool active { false };
    };
} // namespace SimpleX0X