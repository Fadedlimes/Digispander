#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include "Session.h"

namespace expander {

class SessionJson {
public:
    static juce::var toVar(const Session& s);
    static Session fromVar(const juce::var& v);
    static bool save(const Session& s, const juce::File& file);
    static Session load(const juce::File& file);
};

}  // namespace expander