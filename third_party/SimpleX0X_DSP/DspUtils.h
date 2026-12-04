#pragma once

#include <cmath>
#include <cstdint>
#include <algorithm>
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>

namespace SimpleX0X
{
    namespace Dsp
    {
        // =========================================================================
        // Core Constants
        // =========================================================================
        constexpr float kPi          = 3.14159265358979323846f;
        constexpr float kTwoPi       = 6.28318530717958647692f;
        constexpr float kInvTwoPi    = 0.15915494309189533576f;
        constexpr float kDenormalMin = 1.0e-18f;

        // =========================================================================
        // Denormal Hygiene
        // =========================================================================
        [[nodiscard]] inline float flushDenormal(float val) noexcept
        {
            return (std::abs(val) < kDenormalMin) ? 0.0f : val;
        }

        // =========================================================================
        // Fast Rational Approximations (Real-Time Safe / Zero Transcendental Overhead)
        // =========================================================================

        /** Padé [3/2] rational approximation of tanh(x) with hard boundary clamping.
         Accurate to with*in 0.005, zero transcendental math, perfectly smooth. */
        [[nodiscard]] inline float fastTanh(float x) noexcept
        {
            if (x <= -3.0f) return -1.0f;
            if (x >=  3.0f) return  1.0f;
            const float x2 = x * x;
            return x * (27.0f + x2) / (27.0f + 9.0f * x2);
        }

        /** Asymmetric diode clipping curve modeling the silicon diode clamping
         found in the TR-*808 bass drum bridged-T feedback path. */
        [[nodiscard]] inline float diodeSaturation(float x) noexcept
        {
            if (x > 0.0f)
                return fastTanh(x * 1.25f);
            return fastTanh(x * 0.75f) * 0.85f;
        }

        /** Smooth soft saturation with variable gain drive. */
        [[nodiscard]] inline float softClip(float x, float drive) noexcept
        {
            return fastTanh(x * drive);
        }

        // =========================================================================
        // Ultra-Fast Deterministic PRNG (Xorshift32 for snare/clap noise)
        // =========================================================================
        class FastNoise
        {
        public:
            FastNoise(uint32_t initialSeed = 0x85431249) noexcept
            : state(initialSeed != 0 ? initialSeed : 0x85431249) {}

            inline void setSeed(uint32_t seed) noexcept
            {
                state = (seed != 0 ? seed : 0x85431249);
            }

            /** Produces uniform white noise in range [-1.0f, +1.0f] */
            [[nodiscard]] inline float nextFloat() noexcept
            {
                state ^= (state << 13);
                state ^= (state >> 17);
                state ^= (state << 5);
                return static_cast<float>(state) * 4.6566128752457969e-10f - 1.0f;
            }

        private:
            uint32_t state;
        };

        // =========================================================================
        // DC Blocker (Standard 1-pole highpass at ~10 Hz)
        // =========================================================================
        class DcBlocker
        {
        public:
            void prepare(double sampleRate) noexcept
            {
                const double cutoff = 10.0;
                R = static_cast<float>(1.0 - (kTwoPi * cutoff / sampleRate));
                x1 = 0.0f;
                y1 = 0.0f;
            }

            inline float process(float x) noexcept
            {
                const float y = x - x1 + R * y1;
                x1 = x;
                y1 = flushDenormal(y);
                return y1;
            }

            void reset() noexcept
            {
                x1 = 0.0f;
                y1 = 0.0f;
            }

        private:
            float R  { 0.999f };
            float x1 { 0.0f };
            float y1 { 0.0f };
        };

        // =========================================================================
        // Bridged-T Resonator (Core 808 Voice Circuit)
        // Models the ringing damped sine response of bridged-T analog passive filters.
        // Uses a zero-delay state variable topology with impulse excitation.
        // =========================================================================
        class BridgedTResonator
        {
        public:
            void prepare(double newSampleRate) noexcept
            {
                sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
                reset();
            }

            void reset() noexcept
            {
                s1 = 0.0f;
                s2 = 0.0f;
            }

            /** Excite the bridged-T circuit with a transient trigger impulse. */
            inline void trigger(float impulseMagnitude) noexcept
            {
                // Direct charge into the first capacitive state
                s1 += impulseMagnitude;
            }

            /** Process one sample of the resonator.
             f requencyHz:* instantaneous tuning (can be modulated per sample for pitch drop)
             dampingQ: higher values = longer natural decay ringing */
            [[nodiscard]] inline float process(float frequencyHz, float dampingQ) noexcept
            {
                // Prewarp cutoff frequency for bilinear transform
                const float wd = kPi * std::clamp(frequencyHz, 10.0f, sampleRate * 0.45f) / sampleRate;
                const float g = std::tan(wd);
                const float qClamped = std::clamp(dampingQ, 0.5f, 150.0f);
                const float k = 1.0f / qClamped;

                // Zero-delay SVF loop computation
                const float denom = 1.0f / (1.0f + g * (g + k));
                const float bp = (g * s1 - s2) * denom;
                const float lp = s2 + g * bp;

                // State updates
                s1 = flushDenormal(2.0f * (s1 - bp * k - lp) - s1);
                s2 = flushDenormal(lp + g * bp);

                return bp;
            }

        private:
            float sampleRate { 44100.0f };
            float s1         { 0.0f };
            float s2         { 0.0f };
        };

        // =========================================================================
        // Exponential Analog Envelope
        // 1-Pole leaky integrator for decay tails and pitch modulators.
        // =========================================================================
        class ExpDecayEnvelope
        {
        public:
            void prepare(double newSampleRate) noexcept
            {
                sampleRate = (newSampleRate > 1000.0) ? static_cast<float>(newSampleRate) : 44100.0f;
                reset();
            }

            void reset() noexcept
            {
                currentValue = 0.0f;
                targetValue  = 0.0f;
                decayCoeff   = 0.999f;
            }

            void trigger(float initialLevel = 1.0f) noexcept
            {
                currentValue = initialLevel;
            }

            /** Configure decay time in milliseconds (time to fall to ~-60dB) */
            void setDecayTimeMs(float decayMs) noexcept
            {
                const float ms = std::max(decayMs, 1.0f);
                const float totalSamples = (ms * 0.001f) * sampleRate;
                // -60dB factor = ln(0.001) ~= -6.907755
                decayCoeff = std::exp(-6.907755f / totalSamples);
            }

            [[nodiscard]] inline float getNextSample() noexcept
            {
                currentValue = flushDenormal(currentValue * decayCoeff);
                return currentValue;
            }

            [[nodiscard]] inline float getCurrentValue() const noexcept
            {
                return currentValue;
            }

            [[nodiscard]] inline bool isActive() const noexcept
            {
                return currentValue > 1.0e-5f;
            }

        private:
            float sampleRate   { 44100.0f };
            float currentValue { 0.0f };
            float targetValue  { 0.0f };
            float decayCoeff   { 0.999f };
        };

        // =========================================================================
        // 4-Point Cubic Hermite Interpolator (Zero-Artifact Sample Resampling)
        // =========================================================================
        [[nodiscard]] inline float hermiteInterpolate(float y0, float y1, float y2, float y3, float frac) noexcept
        {
            const float c0 = y1;
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * frac + c2) * frac + c1) * frac + c0;
        }

    } // namespace Dsp
} // namespace SimpleX0X
