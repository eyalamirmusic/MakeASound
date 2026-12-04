#pragma once

#include "../Host/PluginWrapper.h"

#include <CoreFoundation/CoreFoundation.h>

#include <optional>
#include <string>

namespace MakeASound::AU
{

// The key a ClassInfo dictionary keeps our document under, beside the SDK's.
CFStringRef classInfoStateKey() noexcept;

// A document read out of an AU v2 ClassInfo dictionary, or an AUv3's fullState
// of the same shape.
struct ClassInfoState
{
    std::string bytes;

    // Nullopt for our own document.
    std::optional<ForeignOrigin> foreign;

    // Ours through loadState, another framework's through loadForeignState.
    void loadInto(PluginWrapper& wrapper, StateContext context) const;
};

// The first the dictionary carries of: our document, a JUCE build's non-empty
// `jucePluginState` (as `juceOrigin`), a Tamber Plug build's non-empty
// `TamberPlugState`. Nullopt for none, or for a list that is no dictionary.
std::optional<ClassInfoState> readClassInfoState(CFPropertyListRef classInfo,
                                                 ForeignOrigin juceOrigin);

} // namespace MakeASound::AU
