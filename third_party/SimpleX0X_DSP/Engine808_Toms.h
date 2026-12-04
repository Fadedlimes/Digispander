#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DspUtils.h"

namespace SimpleX0X
{
    class Engine808_Tom
    {
    public:
        enum class TomModel
        {
            Low = 0,
            Mid,
            High
        };

        Engine808_Tom() noexcept = default;

        void prepare(double sampleRate, TomModel model) noexcept
        {
            fs = (sampleRate > 1000.0) ? static_cast<float>(sampleRate) : 44100.0f;
            invFs = 1.0f / fs;

            switch (model)
            {
                case TomModel::Low:
                    nominalTomFreq   = 98.0f;  // Low Tom (G2)
                    nominalCongaFreq = 200.0f; // Low Conga (G3)
                    break;
                case TomModel::Mid:
                    nominalTomFreq   = 138.0f; // Mid Tom (C#3)
                    nominalCongaFreq = 280.0f; // Mid Conga (C#4)
                    break;
                case TomModel::High:
                    nominalTomFreq   = 196.0f; // High Tom (G3)
                    nominalCongaFreq = 410.0f; // High Conga (G#4)
                    break;
            }

            // 4ms micro-crossfade for click-free rolls
            fadeSpeed = 1.0f / (0.004f * fs);

            // Natural 20ms membrane pitch settle
            pitchDecayCoeff = std::exp(-1.0f / (0.020f * fs));

            // Fast acoustic stick pulse decay (~2.5ms)
            stickDecayCoeff = std::exp(-1.0f / (0.0025f * fs));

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

        /** Excite the bridged-T resonator.
            isConga: Selects authentic TR-808 Conga vs Tom mode */
        void trigger(float velocity, bool isConga = false) noexcept
        {
            const float vel = std::clamp(velocity, 0.01f, 1.0f);

            currentVoice = 1 - currentVoice;
            auto& v = voices[static_cast<size_t>(currentVoice)];

            const float baseFreq = isConga ? nominalCongaFreq : nominalTomFreq;
            const float omega0 = Dsp::kTwoPi * baseFreq * invFs;

            // Calibrated resonant drive: sits solidly at -3.5 dBFS peak
            const float targetPeak = (isConga ? 0.62f : 0.65f) * vel;

            v.y1 = targetPeak * std::sin(omega0);
            v.y2 = 0.0f;
            v.pitchEnv = 1.0f;
            v.stickEnv = vel;
            v.attEnv = 0.0f;
            v.fadeGain = 1.0f;
            v.isConga = isConga;
            v.active = true;

            active = true;
        }

        /** Render a single audio sample.
            tuneSemi: Semitone offset (-12 to +12 st)
            attackKnob: 0.0 (Left: 0ms, hardest hit) -> 1.0 (Right: 35ms, softest swell)
            decayMs: Bridged-T resonance decay (60ms to 600ms)
            tone: 0.0 (dark wooden thud) to 1.0 (bright open acoustic resonance)
            punch: Stick impact presence (0.0 = mellow, 1.0 = crisp punchy strike)
            isConga: Real-time selector switch (Tom vs Conga) */
        [[nodiscard]] inline float processSample(float tuneSemi, float attackKnob, float decayMs, float tone, float punch, bool isConga = false) noexcept
        {
            if (!active)
                return 0.0f;

            // 1. ADSR Attack Rise Time (Left: 0ms -> Right: 35ms)
            const float clampedAttack = std::clamp(attackKnob, 0.0f, 1.0f);
            const float attackRiseMs = std::pow(clampedAttack, 1.5f) * 35.0f;
            const float attAlpha = (attackRiseMs < 0.2f) ? 1.0f : (1.0f - std::exp(-1.0f / (attackRiseMs * 0.001f * fs)));

            const float clampedPunch = std::clamp(punch, 0.0f, 1.0f);
            const float clampedDecay = std::clamp(decayMs, 60.0f, 600.0f);
            const float decaySec = clampedDecay * 0.001f;

            float outSample = 0.0f;
            bool anyVoiceActive = false;

            for (size_t i = 0; i < 2; ++i)
            {
                auto& v = voices[i];
                if (v.active)
                {
                    anyVoiceActive = true;

                    const bool voiceConga = v.isConga || isConga;
                    const float baseNominal = voiceConga ? nominalCongaFreq : nominalTomFreq;

                    // Calibrated damping: natural ~280ms decay without endless droning
                    const float tau = (decaySec * (voiceConga ? 0.35f : 0.28f));
                    const float damping = std::clamp(std::exp(-1.0f / (tau * fs)), 0.940f, 0.9995f);

                    // Natural downward pitch settle (3.5 semitones over 20ms in Tom mode; 1.0 st in Conga)
                    const float pitchSettle = v.pitchEnv * (voiceConga ? 1.0f : (1.5f + clampedPunch * 2.0f));
                    v.pitchEnv = Dsp::flushDenormal(v.pitchEnv * pitchDecayCoeff);

                    const float baseFreq = baseNominal * std::pow(2.0f, (tuneSemi + pitchSettle) / 12.0f);
                    const float currentFreq = std::clamp(baseFreq, 35.0f, 2200.0f);

                    const float omega = Dsp::kTwoPi * currentFreq * invFs;
                    const float cosOmega = std::cos(omega);

                    // 2-pole pure Bridged-T resonance
                    const float y0 = damping * (2.0f * cosOmega * v.y1 - damping * v.y2);
                    v.y2 = v.y1;
                    v.y1 = Dsp::flushDenormal(y0);

                    // Organic 808 shell warmth (gentle 2nd harmonic, ZERO comb distortion)
                    const float bodyWarm = y0 + 0.12f * (y0 * y0 * (y0 > 0.0f ? 1.0f : -1.0f));

                    // Acoustic Drumstick Strike Pulse (1.5ms Hann-windowed contact pulse, NO secondary sine)
                    float stickPulse = 0.0f;
                    if (clampedPunch > 0.01f && v.stickEnv > 1.0e-4f)
                    {
                        stickPulse = v.stickEnv * (clampedPunch * 0.22f);
                        v.stickEnv = Dsp::flushDenormal(v.stickEnv * stickDecayCoeff);
                    }

                    float voiceSig = bodyWarm + stickPulse;

                    // Attack softening envelope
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

                    if (std::abs(v.y1) < 1.0e-6f && std::abs(v.y2) < 1.0e-6f && v.stickEnv < 1.0e-4f)
                    {
                        v.active = false;
                    }
                }
            }

            // Headroom protection (gentle smooth rounding)
            const float scaled = outSample / (1.0f + 0.12f * std::abs(outSample));

            // Tone Low-Pass Filter (150 Hz to 4500 Hz)
            const float clampedTone = std::clamp(tone, 0.0f, 1.0f);
            const float toneCutoff = 150.0f + std::pow(clampedTone, 1.8f) * 4350.0f;
            const float toneAlpha = std::clamp(Dsp::kTwoPi * toneCutoff * invFs, 0.005f, 0.98f);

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
        struct TomSubVoice
        {
            float y1       { 0.0f };
            float y2       { 0.0f };
            float pitchEnv { 0.0f };
            float stickEnv { 0.0f };
            float attEnv   { 0.0f };
            float fadeGain { 0.0f };
            bool  isConga  { false };
            bool  active   { false };

            void reset() noexcept
            {
                y1 = 0.0f;
                y2 = 0.0f;
                pitchEnv = 0.0f;
                stickEnv = 0.0f;
                attEnv = 0.0f;
                fadeGain = 0.0f;
                isConga = false;
                active = false;
            }
        };

        float fs               { 44100.0f };
        float invFs            { 1.0f / 44100.0f };
        float nominalTomFreq   { 98.0f };
        float nominalCongaFreq = 200.0f;
        float fadeSpeed        { 0.01f };
        float pitchDecayCoeff  { 0.0f };
        float stickDecayCoeff  { 0.0f };

        std::array<TomSubVoice, 2> voices {};
        int currentVoice { 0 };

        float toneLpState { 0.0f };

        bool active { false };
    };
} // namespace SimpleX0X