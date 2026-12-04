#pragma once

#include "../Core/Description.h"
#include "../Core/Plugin.h"

#include <AudioToolbox/AudioToolbox.h>

#include <string>
#include <string_view>

namespace MakeASound::AU
{

// What the bundle's plist and the factory say about one plugin class. SDK-free,
// so the plist generator links it without the AudioUnitSDK.
struct ComponentInfo
{
    OSType type = kAudioUnitType_Effect;
    OSType subtype = 0;
    OSType manufacturer = 0;
    int numInputBuses = 0;
    int numOutputBuses = 0;
};

// Constructs the plugin once to read its layout: the description's auType when
// set (a port keeping its JUCE build's JucePlugin_AUMainType), otherwise an
// instrument is 'aumu', a MIDI effect 'aumi', an effect with a MIDI input 'aumf',
// any other effect 'aufx'.
ComponentInfo componentInfoFor(const ModuleDescription& module,
                               const PluginDescription& plugin);

// Null when no plugin of the module has that subtype.
const PluginDescription* findPlugin(const ModuleDescription& module,
                                    OSType subtype) noexcept;

std::string fourCCString(OSType code);

constexpr auto maxPublishedChannels = 8;

// The main input and output channel counts an Audio Unit publishes
// (SupportedNumChannels, channelCapabilities): each pair from 1 to
// maxPublishedChannels a side, 0 for a side with no bus, that the plugin accepts
// on top of `layout`.
Vector<AUChannelInfo> publishedChannelPairs(const Plugin& plugin,
                                            const BusLayout& layout);

// The standard AudioComponents tag an app extension lists for the category:
// "Synthesizer", "MIDI" or "Effects".
std::string_view componentTag(Category category) noexcept;

// "major.minor.patch" as AudioComponents wants it: major << 16 | minor << 8 |
// patch, a missing or unreadable part counting as 0.
UInt32 versionNumber(std::string_view version) noexcept;

} // namespace MakeASound::AU
