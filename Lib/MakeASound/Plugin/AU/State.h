#pragma once

#include <CoreFoundation/CoreFoundation.h>

#include <eacp/Core/Apple/CFRef.h>

#include <string_view>

namespace MakeASound::AU
{

// The plugin's document rides in the SDK's ClassInfo dictionary under one key of
// its own (classInfoStateKey()), beside the codes and parameter data the SDK
// writes and checks. readClassInfoState() reads it back.
void writeState(CFPropertyListRef classInfo, std::string_view document);

using CFOwnedPropertyList = eacp::CFRef<CFPropertyListRef>;

// The SDK restores only a ClassInfo `version` of 0, the saved-state format's,
// but an AUAudioUnit's own fullState writes 1. For a dictionary carrying 1, a
// copy carrying 0; null for anything else, which goes to the SDK as it is.
CFOwnedPropertyList copyWithStateVersionZero(CFPropertyListRef classInfo);

// A copy for the SDK's restore of another framework's ClassInfo (JUCE's, Plug's,
// whose ids are its own indices), as JUCE's own RestoreState makes one: `data`
// removed, so its parameter ids never reach Globals() (which would grow in map
// mode), and a `version` of 1 made 0. Null when the list is no dictionary.
CFOwnedPropertyList copyWithoutParameterData(CFPropertyListRef classInfo);

} // namespace MakeASound::AU
