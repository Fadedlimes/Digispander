#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DspUtils.h"

namespace SimpleX0X
{
    class Engine808_SD
    {
    public:
        Engine808_SD() noexcept = default;

        void prepare(double sampleRate) noexcept
        {
            fs = (sampleRate > 1000.0) ? static_cast<float>(sampleRate) : 44100.0f;
            invFs = 1.0f / fs;

            // 4ms micro-crossfade for click-free 16th/32nd note snare rolls
            fadeSpeed = 1.0f / (0.004f * fs);

            // Fast stick-crack noise envelope decay (~14ms)
            crackDecayCoeff = std::exp(-1.0f / (0.014f * fs));

            noiseGen.setSeed(0x78912345);
            reset();
        }

        void reset() noexcept
        {
            for (auto& v : voices)
                v.reset();

            currentVoice = 0;
            active = false;
        }

        /** Excite the dual bridged-T and noise generators. */
        void trigger(float velocity) noexcept
        {
            const float vel = std::clamp(velocity, 0.01f, 1.0f);

            // Switch to alternate ping-pong voice for anti-click rolls
            currentVoice = 1 - currentVoice;
            auto& v = voices[static_cast<size_t>(currentVoice)];

            // Authentic 808 snare shell tuning:
            // Low body = 175 Hz, Upper snap = 280 Hz (NOT 330 Hz!)
            const float f1 = 175.0f;
            const float f2 = 280.0f;
            const float omega1 = Dsp::kTwoPi * f1 * invFs;
            const float omega2 = Dsp::kTwoPi * f2 * invFs;

            // Low body fundamental (175 Hz) is dominant
            v.y1_low  = 0.44f * vel * std::sin(omega1);
            v.y2_low  = 0.0f;

            // Upper shell mode (280 Hz) is gentle, purely for the attack snap
            v.y1_high = 0.20f * vel * std::sin(omega2);
            v.y2_high = 0.0f;

            // Dual-slope noise trigger: fast stick crack + wire buzz
            v.crackEnv = vel;
            v.wireEnv  = vel;
            v.attEnv   = 0.0f;
            v.fadeGain = 1.0f;
            v.active   = true;

            active = true;
        }

        /** Render a single audio sample.
            tuneSemi: Semitone offset (-12 to +12 st)
            attackKnob: 0.0 (Left: 0ms, hardest hit) -> 1.0 (Right: 35ms, softest swell)
            decayMs: Overall decay time (50ms to 1200ms)
            tone: Snare wire noise brightness (0.0 = dark/woody, 1.0 = crisp/sizzly)
            snappy: Snare wire volume blend (0.0 = pure body thud, 1.0 = maximum rattle) */
        [[nodiscard]] inline float processSample(float tuneSemi, float attackKnob, float decayMs, float tone, float snappy) noexcept
        {
            if (!active)
                return 0.0f;

            // 1. Resonant Frequencies (Authentic 175 Hz / 280 Hz shell)
            const float pitchRatio = std::pow(2.0f, tuneSemi / 12.0f);
            const float freqLow  = std::clamp(175.0f * pitchRatio, 50.0f, 500.0f);
            const float freqHigh = std::clamp(280.0f * pitchRatio, 80.0f, 800.0f);

            const float omegaLow  = Dsp::kTwoPi * freqLow * invFs;
            const float omegaHigh = Dsp::kTwoPi * freqHigh * invFs;
            const float cosLow    = std::cos(omegaLow);
            const float cosHigh   = std::cos(omegaHigh);

            // 2. Damping Factors:
            // The upper 280 Hz resonance is hyper-damped (~22ms) so it never sounds like a tom ring!
            // The lower 175 Hz resonance decays in ~55ms for a tight wooden thud.
            const float clampedDecay = std::clamp(decayMs, 50.0f, 1200.0f);
            const float decaySec = clampedDecay * 0.001f;

            const float tauLow  = decaySec * 0.28f; // ~56ms at nominal 200ms
            const float tauHigh = decaySec * 0.11f; // ~22ms at nominal 200ms (fast impact snap)

            const float dampingLow  = std::clamp(std::exp(-1.0f / (tauLow * fs)), 0.900f, 0.9990f);
            const float dampingHigh = std::clamp(std::exp(-1.0f / (tauHigh * fs)), 0.850f, 0.9950f);

            // 3. Snappy Snare Wire Tail Decay Time
            const float tauWire = decaySec * 0.65f;
            const float wireDecayCoeff = std::clamp(std::exp(-1.0f / (tauWire * fs)), 0.980f, 0.9999f);

            // 4. Tone Filter Cutoff for Snare Wires (High-pass network, 900 Hz to 4500 Hz)
            const float clampedTone = std::clamp(tone, 0.0f, 1.0f);
            const float noiseCutoff = 900.0f + std::pow(clampedTone, 1.8f) * 3600.0f;
            const float noiseAlpha  = std::clamp(Dsp::kTwoPi * noiseCutoff * invFs, 0.01f, 0.95f);

            // Snappy mix scaling
            const float clampedSnappy = std::clamp(snappy, 0.0f, 1.0f);
            const float snappyGain = clampedSnappy * 1.45f;

            // 5. ADSR Attack Time Mapping:
            // Left  (0.0): 0 ms attack time -> Instantaneous, punchiest hit (attAlpha = 1.0)
            // Right (1.0): 35 ms attack time -> Softened wash/swell
            const float clampedAttack = std::clamp(attackKnob, 0.0f, 1.0f);
            const float attackRiseMs = std::pow(clampedAttack, 1.5f) * 35.0f;
            const float attAlpha = (attackRiseMs < 0.2f) ? 1.0f : (1.0f - std::exp(-1.0f / (attackRiseMs * 0.001f * fs)));

            float outSample = 0.0f;
            bool anyVoiceActive = false;

            for (size_t i = 0; i < 2; ++i)
            {
                auto& v = voices[i];
                if (v.active)
                {
                    anyVoiceActive = true;

                    // Low 175 Hz Bridged-T shell resonator (wooden body thump)
                    const float y0_low = dampingLow * (2.0f * cosLow * v.y1_low - dampingLow * v.y2_low);
                    v.y2_low = v.y1_low;
                    v.y1_low = Dsp::flushDenormal(y0_low);

                    // High 280 Hz Bridged-T shell resonator (fast transient head snap)
                    const float y0_high = dampingHigh * (2.0f * cosHigh * v.y1_high - dampingHigh * v.y2_high);
                    v.y2_high = v.y1_high;
                    v.y1_high = Dsp::flushDenormal(y0_high);

                    const float body = y0_low + y0_high;

                    // White noise generation & high-pass filtering
                    const float rawNoise = noiseGen.nextFloat();
                    v.hpState = Dsp::flushDenormal(v.hpState + noiseAlpha * (rawNoise - v.hpState));
                    const float filteredNoise = rawNoise - v.hpState;

                    // Dual-slope noise: fast stick crack (14ms) + wire sizzle
                    const float noiseAmp = (0.55f * v.crackEnv + 0.45f * v.wireEnv) * snappyGain;
                    v.crackEnv = Dsp::flushDenormal(v.crackEnv * crackDecayCoeff);
                    v.wireEnv  = Dsp::flushDenormal(v.wireEnv  * wireDecayCoeff);

                    const float noiseSig = filteredNoise * noiseAmp;

                    // Apply attack softening envelope
                    if (attAlpha >= 1.0f)
                    {
                        v.attEnv = 1.0f;
                    }
                    else
                    {
                        v.attEnv = Dsp::flushDenormal(v.attEnv + attAlpha * (1.0f - v.attEnv));
                    }

                    // Crossfade decay upon retrigger
                    if (static_cast<int>(i) != currentVoice)
                    {
                        v.fadeGain -= fadeSpeed;
                        if (v.fadeGain <= 0.0f)
                        {
                            v.active = false;
                            v.fadeGain = 0.0f;
                        }
                    }

                    const float voiceOut = (body + noiseSig) * v.attEnv * v.fadeGain;
                    outSample += voiceOut;

                    if (std::abs(v.y1_low) < 1.0e-6f && std::abs(v.y1_high) < 1.0e-6f && v.wireEnv < 1.0e-5f)
                    {
                        v.active = false;
                    }
                }
            }

            // 6. Analog Saturation (Keeps initial crack punchy and cohesive)
            const float saturated = outSample / (1.0f + 0.15f * std::abs(outSample));

            if (!anyVoiceActive)
            {
                reset();
                return 0.0f;
            }

            return saturated;
        }

        [[nodiscard]] bool isActive() const noexcept { return active; }

    private:
        struct SnareSubVoice
        {
            float y1_low   { 0.0f };
            float y2_low   { 0.0f };
            float y1_high  { 0.0f };
            float y2_high  { 0.0f };
            float crackEnv { 0.0f };
            float wireEnv  { 0.0f };
            float hpState  { 0.0f };
            float attEnv   { 0.0f };
            float fadeGain { 0.0f };
            bool  active   { false };

            void reset() noexcept
            {
                y1_low   = 0.0f;
                y2_low   = 0.0f;
                y1_high  = 0.0f;
                y2_high  = 0.0f;
                crackEnv = 0.0f;
                wireEnv  = 0.0f;
                hpState  = 0.0f;
                attEnv   = 0.0f;
                fadeGain = 0.0f;
                active   = false;
            }
        };

        float fs              { 44100.0f };
        float invFs           { 1.0f / 44100.0f };
        float fadeSpeed       { 0.01f };
        float crackDecayCoeff { 0.0f };

        // Deterministic PRNG for snappy noise
        Dsp::FastNoise noiseGen;

        // Dual voice ping-pong for click-free rolls
        std::array<SnareSubVoice, 2> voices {};
        int currentVoice { 0 };

        bool active { false };
    };
} // namespace SimpleX0X