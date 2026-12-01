#include "CLAPPresets.h"
#include "CLAPModule.h"

#include <clap/factory/preset-discovery.h>
#include <clap/version.h>

#include <cstring>

namespace MakeASound::Hosting
{

namespace
{
// What one provider's init() declared that this host reads: whether it has a
// location of kind PLUGIN.
struct Indexer
{
    clap_preset_discovery_indexer clap {};
    bool pluginLocation = false;
};

Indexer& indexerOf(const clap_preset_discovery_indexer* indexer) noexcept
{
    return *static_cast<Indexer*>(indexer->indexer_data);
}

bool declareFiletype(const clap_preset_discovery_indexer*,
                     const clap_preset_discovery_filetype*) noexcept
{
    return true;
}

bool declareLocation(const clap_preset_discovery_indexer* indexer,
                     const clap_preset_discovery_location* location) noexcept
{
    if (location != nullptr
        && location->kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN)
        indexerOf(indexer).pluginLocation = true;

    return true;
}

bool declareSoundpack(const clap_preset_discovery_indexer*,
                      const clap_preset_discovery_soundpack*) noexcept
{
    return true;
}

const void* indexerExtension(const clap_preset_discovery_indexer*,
                             const char*) noexcept
{
    return nullptr;
}

// The presets one get_metadata() reports, each with the plugin ids it names.
struct Receiver
{
    struct Entry
    {
        CLAPPreset preset;
        bool namesAny = false;
        bool namesPlugin = false;
    };

    clap_preset_discovery_metadata_receiver clap {};
    std::string_view pluginId;
    Vector<Entry> entries;
};

Receiver&
    receiverOf(const clap_preset_discovery_metadata_receiver* receiver) noexcept
{
    return *static_cast<Receiver*>(receiver->receiver_data);
}

void onError(const clap_preset_discovery_metadata_receiver*,
             int32_t,
             const char*) noexcept
{
}

bool beginPreset(const clap_preset_discovery_metadata_receiver* receiver,
                 const char* name,
                 const char* loadKey) noexcept
{
    // Of kind PLUGIN, a preset is nothing without its key.
    if (loadKey == nullptr)
        return true;

    try
    {
        auto entry = Receiver::Entry();
        entry.preset.name = name != nullptr ? name : "";
        entry.preset.loadKey = loadKey;
        receiverOf(receiver).entries.add(std::move(entry));
    }
    catch (...)
    {
        return false;
    }

    return true;
}

void addPluginId(const clap_preset_discovery_metadata_receiver* receiver,
                 const clap_universal_plugin_id* id) noexcept
{
    auto& self = receiverOf(receiver);

    if (self.entries.empty() || id == nullptr || id->abi == nullptr
        || id->id == nullptr || std::strcmp(id->abi, "clap") != 0)
        return;

    auto& entry = self.entries.back();
    entry.namesAny = true;
    entry.namesPlugin = entry.namesPlugin || self.pluginId == id->id;
}

void ignoreText(const clap_preset_discovery_metadata_receiver*, const char*) noexcept
{
}

void ignoreFlags(const clap_preset_discovery_metadata_receiver*, uint32_t) noexcept
{
}

void ignoreTimestamps(const clap_preset_discovery_metadata_receiver*,
                      clap_timestamp,
                      clap_timestamp) noexcept
{
}

void ignoreExtraInfo(const clap_preset_discovery_metadata_receiver*,
                     const char*,
                     const char*) noexcept
{
}

const clap_preset_discovery_factory* discoveryFactoryOf(const CLAPModule& module)
{
    const auto* factory = static_cast<const clap_preset_discovery_factory*>(
        module.getFactory(CLAP_PRESET_DISCOVERY_FACTORY_ID));

    if (factory == nullptr)
        factory = static_cast<const clap_preset_discovery_factory*>(
            module.getFactory(CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT));

    return factory;
}

// One provider's presets for the plugin, added to `presets`.
void collectFrom(const clap_preset_discovery_provider& provider,
                 std::string_view pluginId,
                 Vector<CLAPPreset>& presets)
{
    auto receiver = Receiver();
    receiver.pluginId = pluginId;
    receiver.clap.receiver_data = &receiver;
    receiver.clap.on_error = onError;
    receiver.clap.begin_preset = beginPreset;
    receiver.clap.add_plugin_id = addPluginId;
    receiver.clap.set_soundpack_id = ignoreText;
    receiver.clap.set_flags = ignoreFlags;
    receiver.clap.add_creator = ignoreText;
    receiver.clap.set_description = ignoreText;
    receiver.clap.set_timestamps = ignoreTimestamps;
    receiver.clap.add_feature = ignoreText;
    receiver.clap.add_extra_info = ignoreExtraInfo;

    if (provider.get_metadata == nullptr
        || !provider.get_metadata(&provider,
                                  CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN,
                                  nullptr,
                                  &receiver.clap))
        return;

    for (auto& entry: receiver.entries)
        if (entry.namesPlugin || !entry.namesAny)
            presets.add(std::move(entry.preset));
}
} // namespace

Vector<CLAPPreset> discoverCLAPPresets(const CLAPModule* module,
                                       std::string_view pluginId,
                                       const std::string& hostName)
{
    auto presets = Vector<CLAPPreset>();

    if (module == nullptr)
        return presets;

    const auto* factory = discoveryFactoryOf(*module);

    if (factory == nullptr || factory->count == nullptr
        || factory->get_descriptor == nullptr || factory->create == nullptr)
        return presets;

    for (auto i = uint32_t {0}; i < factory->count(factory); ++i)
    {
        const auto* descriptor = factory->get_descriptor(factory, i);

        if (descriptor == nullptr || descriptor->id == nullptr)
            continue;

        auto indexer = Indexer();
        indexer.clap.clap_version = CLAP_VERSION;
        indexer.clap.name = hostName.c_str();
        indexer.clap.vendor = "MakeASound";
        indexer.clap.url = "";
        indexer.clap.version = "1.0";
        indexer.clap.indexer_data = &indexer;
        indexer.clap.declare_filetype = declareFiletype;
        indexer.clap.declare_location = declareLocation;
        indexer.clap.declare_soundpack = declareSoundpack;
        indexer.clap.get_extension = indexerExtension;

        const auto* provider =
            factory->create(factory, &indexer.clap, descriptor->id);

        if (provider == nullptr)
            continue;

        if (provider->init != nullptr && provider->init(provider)
            && indexer.pluginLocation)
            collectFrom(*provider, pluginId, presets);

        if (provider->destroy != nullptr)
            provider->destroy(provider);
    }

    return presets;
}

} // namespace MakeASound::Hosting
