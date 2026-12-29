#pragma once

// Objective-C++ only.

#include "../AU/ClassInfoState.h"

#import <Foundation/Foundation.h>
#import <AudioToolbox/AudioToolbox.h>

#include <optional>
#include <string_view>

namespace MakeASound::AUv3
{

// The ClassInfo-shaped dictionary a v2 unit saves (type, subtype, manufacturer,
// version) plus the plugin's document under MakeASoundState, as NSData. The
// version is the saved-state format's, which the AudioUnitSDK requires to be 0,
// not the plugin's: the v2 component on a Mac loads what this writes.
NSDictionary<NSString*, id>* makeState(const AudioComponentDescription& description,
                                       std::string_view document);

// What AU::readClassInfoState reads, a JUCE build's as JuceAUv3 (AUv3.mm's
// getFullState), from a dictionary of this component's; nullopt for another's.
// A Tamber Plug build's is its AU v2 ClassInfo, which a Mac host hands the AUv3
// standing in for it under the same codes.
std::optional<AU::ClassInfoState>
    readState(NSDictionary<NSString*, id>* state,
              const AudioComponentDescription& description);

} // namespace MakeASound::AUv3
