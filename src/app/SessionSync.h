#pragma once

#include "AudioEngine.h"
#include "Session.h"

namespace expander {

void applySessionToEngine(AudioEngine& engine, const Session& session);

}  // namespace expander
