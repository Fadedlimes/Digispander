#pragma once
// Minimal JUCE shim so pure-C++ DSP headers (SimpleX0X) compile in the
// JUCE-independent expander_core. Only the symbols actually used are provided.
namespace juce {
template <class... Ts>
inline void ignoreUnused(Ts&&...) {}
template <class T, class L, class H>
inline const T& clamp(const T& v, const L& lo, const H& hi) {
    return (v < lo) ? static_cast<const T&>(lo) : (hi < v ? static_cast<const T&>(hi) : v);
}
}  // namespace juce