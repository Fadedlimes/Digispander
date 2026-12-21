#pragma once

#include "ExpanderEditor.h"
#include "assets/DinobyteFont.h"

namespace expander {
namespace detail {

// DINOBYTE 6x8 (assets::kDinobyte). ASCII 32..127, bit5=leftmost.
inline const unsigned char* findGlyph(char c) {
    int idx = static_cast<unsigned char>(c) - 32;
    if (idx < 0) idx = 0;
    if (idx > 95) idx = 95;
    return assets::kDinobyte[idx];
}

// Format a duration (seconds) as MM:SS.
inline juce::String mmss(double sec) {
    int total = static_cast<int>(sec);
    if (total < 0) total = 0;
    return juce::String::formatted("%02d:%02d", total / 60, total % 60);
}

}  // namespace detail
}  // namespace expander
