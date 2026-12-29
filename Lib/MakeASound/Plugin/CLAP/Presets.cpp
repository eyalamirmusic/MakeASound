#include "Presets.h"
#include "Adapter.h"
#include "../Core/Identity.h"

#include <clap/version.h>

#include <charconv>
#include <cstring>
#include <vector>

namespace MakeASound::CLAP
{

std::string presetLoadKey(int program)
{
    return std::to_string(program);
}

int programOfLoadKey(const char* key) noexcept
{
    if (key == nullptr)
        return -1;

    const auto* end = key + std::strlen(key);
    auto program = -1;
    auto [last, error] = std::from_chars(key, end, program);

    return error == std::errc() && last == end && last != key && program >= 0
               ? program
               : -1;
}

namespace
{
bool fromLocation(const clap_plugin* plugin,
                  uint32_t kind,
                  const char* location,
                  const char* loadKey) noexcept
{
    return Adapter::from(plugin)->loadPreset(kind, location, loadKey);
}

constexpr auto presetLoad = clap_plugin_preset_load {fromLocation};

// What one provider knows once init() read the classes: each class with
// programs, its CLAP id and their names.
struct ProgramsOfClass
{
    std::string clapId;
    std::vector<std::string> names;
};

struct Provider
{
    clap_preset_discovery_provider clap {};
    const ModuleDescription* module = nullptr;
    std::string bundle;
    const clap_preset_discovery_indexer* indexer = nullptr;
    std::vector<ProgramsOfClass> classes;
};

Provider& providerOf(const clap_preset_discovery_provider* provider) noexcept
{
    return *static_cast<Provider*>(provider->provider_data);
}

std::vector<ProgramsOfClass> readPrograms(const ModuleDescription& module,
                                          std::string_view bundle)
{
    auto classes = std::vector<ProgramsOfClass>();

    for (const auto& description: module.plugins)
    {
        setCurrentPluginFormat(PluginFormat::CLAP);
        auto plugin = description.create();

        if (plugin == nullptr || plugin->numPrograms() <= 0)
            continue;

        auto& entry = classes.emplace_back();
        entry.clapId = clapIdFor(bundle, description);

        for (auto i = 0; i < plugin->numPrograms(); ++i)
            entry.names.push_back(plugin->programName(i));
    }

    return classes;
}

bool providerInit(const clap_preset_discovery_provider* provider) noexcept
{
    auto& self = providerOf(provider);

    try
    {
        self.classes = readPrograms(*self.module, self.bundle);
    }
    catch (...)
    {
        return false;
    }

    if (self.classes.empty())
        return true;

    const auto location =
        clap_preset_discovery_location {CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT,
                                        "Factory Presets",
                                        CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN,
                                        nullptr};
    self.indexer->declare_location(self.indexer, &location);
    return true;
}

void providerDestroy(const clap_preset_discovery_provider* provider) noexcept
{
    delete &providerOf(provider);
}

bool providerMetadata(
    const clap_preset_discovery_provider* provider,
    uint32_t kind,
    const char* location,
    const clap_preset_discovery_metadata_receiver* receiver) noexcept
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN || location != nullptr
        || receiver == nullptr)
        return false;

    try
    {
        for (const auto& entry: providerOf(provider).classes)
        {
            const auto pluginId =
                clap_universal_plugin_id {"clap", entry.clapId.c_str()};

            for (auto i = 0; i < static_cast<int>(entry.names.size()); ++i)
            {
                const auto key = presetLoadKey(i);

                if (!receiver->begin_preset(
                        receiver,
                        entry.names[static_cast<size_t>(i)].c_str(),
                        key.c_str()))
                    return true;

                receiver->add_plugin_id(receiver, &pluginId);
                receiver->set_flags(receiver,
                                    CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
            }
        }
    }
    catch (...)
    {
        return false;
    }

    return true;
}

const void* providerExtension(const clap_preset_discovery_provider*,
                              const char*) noexcept
{
    return nullptr;
}

const PresetDiscovery& ownerOf(const clap_preset_discovery_factory* factory) noexcept
{
    return *reinterpret_cast<const PresetDiscovery::Table*>(factory)->owner;
}

uint32_t providerCount(const clap_preset_discovery_factory*) noexcept
{
    return 1;
}

const clap_preset_discovery_provider_descriptor*
    describeProvider(const clap_preset_discovery_factory* factory,
                     uint32_t index) noexcept
{
    return index == 0 ? ownerOf(factory).descriptor() : nullptr;
}

const clap_preset_discovery_provider*
    createProvider(const clap_preset_discovery_factory* factory,
                   const clap_preset_discovery_indexer* indexer,
                   const char* providerId) noexcept
{
    return ownerOf(factory).create(indexer, providerId);
}
} // namespace

const clap_plugin_preset_load* presetLoadExtension() noexcept
{
    return &presetLoad;
}

PresetDiscovery::PresetDiscovery(const ModuleDescription& moduleToUse,
                                 std::string_view bundleId)
    : module(moduleToUse)
    , bundle(bundleId)
    , providerId(std::string(bundleId) + ".presets")
    , providerName(std::string(moduleToUse.vendor) + " factory presets")
    , vendor(moduleToUse.vendor)
{
    providerDescriptor.clap_version = CLAP_VERSION;
    providerDescriptor.id = providerId.c_str();
    providerDescriptor.name = providerName.c_str();
    providerDescriptor.vendor = vendor.c_str();

    table.factory = {providerCount, describeProvider, createProvider};
    table.owner = this;
}

const clap_preset_discovery_provider*
    PresetDiscovery::create(const clap_preset_discovery_indexer* indexer,
                            const char* id) const noexcept
{
    if (indexer == nullptr || id == nullptr || providerId != id
        || !clap_version_is_compatible(indexer->clap_version))
        return nullptr;

    try
    {
        auto* provider = new Provider();
        provider->module = &module;
        provider->bundle = bundle;
        provider->indexer = indexer;
        provider->clap.desc = &providerDescriptor;
        provider->clap.provider_data = provider;
        provider->clap.init = providerInit;
        provider->clap.destroy = providerDestroy;
        provider->clap.get_metadata = providerMetadata;
        provider->clap.get_extension = providerExtension;
        return &provider->clap;
    }
    catch (...)
    {
        return nullptr;
    }
}

} // namespace MakeASound::CLAP
