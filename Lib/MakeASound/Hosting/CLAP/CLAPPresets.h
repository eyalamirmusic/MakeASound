#pragma once

// Internal to the CLAP format: the host side of clap.preset-discovery-factory,
// for a hosted plugin's programs.

#include "../../Common/Common.h"

#include <string>
#include <string_view>

namespace MakeASound::Hosting
{

class CLAPModule;

// A preset a hosted CLAP plugin can load through clap.preset-load: a location of
// kind CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN (no path) and its load key.
struct CLAPPreset
{
    std::string name;
    std::string loadKey;
};

// Every preset the module's preset-discovery providers report for plugin
// `pluginId`, in the order they report them: each provider is created and
// init()ed against an indexer named `hostName`, and asked for the metadata of
// each location of kind PLUGIN it declares. A preset naming no plugin id at all
// is taken as the plugin's, one naming only others is not. Locations of kind
// FILE (preset files on disk) are not crawled, so their presets are not
// listed; nor are a provider's sound packs or file types read. Empty for a
// null module or one with no discovery factory. Message thread.
Vector<CLAPPreset> discoverCLAPPresets(const CLAPModule* module,
                                       std::string_view pluginId,
                                       const std::string& hostName);

} // namespace MakeASound::Hosting
