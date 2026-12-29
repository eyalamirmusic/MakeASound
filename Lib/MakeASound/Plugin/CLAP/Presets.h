#pragma once

#include "../Core/Description.h"

#include <clap/ext/preset-load.h>
#include <clap/factory/preset-discovery.h>

#include <string>
#include <string_view>

namespace MakeASound::CLAP
{

// A program's load key: its index in decimal. The location is always of kind
// CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, with no path: the programs are the
// plugin's own (Plugin::numPrograms()).
std::string presetLoadKey(int program);

// The program a load key names, or -1 for one that names none.
int programOfLoadKey(const char* key) noexcept;

// clap.preset-load, which the Adapter offers when its plugin has programs.
const clap_plugin_preset_load* presetLoadExtension() noexcept;

// The clap.preset-discovery-factory over every plugin in `module`, which must
// outlive it: one provider for the module, whose init() makes an instance of
// each class (description.create(), no host, no wrapper), keeps its program
// names and, when any class has one, declares one location of kind PLUGIN,
// "Factory Presets", flagged factory content. get_metadata() reports each
// program as a preset of that location, its load key presetLoadKey(), its
// plugin id the class's CLAP id (clapIdFor). The instances are made on whatever
// thread the indexer calls from, so a plugin's constructor must not need the
// message thread to report its programs.
class PresetDiscovery
{
public:
    PresetDiscovery(const ModuleDescription& module, std::string_view bundleId);

    PresetDiscovery(const PresetDiscovery&) = delete;
    PresetDiscovery& operator=(const PresetDiscovery&) = delete;

    const clap_preset_discovery_factory* get() const noexcept
    {
        return &table.factory;
    }

    // Null for an unknown id or an incompatible indexer.
    const clap_preset_discovery_provider*
        create(const clap_preset_discovery_indexer* indexer,
               const char* providerId) const noexcept;

    const clap_preset_discovery_provider_descriptor* descriptor() const noexcept
    {
        return &providerDescriptor;
    }

    // The C table first, so the factory pointer a callback gets leads back to
    // its owner.
    struct Table
    {
        clap_preset_discovery_factory factory {};
        const PresetDiscovery* owner = nullptr;
    };

private:
    const ModuleDescription& module;
    std::string bundle;
    std::string providerId;
    std::string providerName;
    std::string vendor;
    clap_preset_discovery_provider_descriptor providerDescriptor {};
    Table table;
};

} // namespace MakeASound::CLAP
