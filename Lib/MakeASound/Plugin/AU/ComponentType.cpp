#include "ComponentType.h"
#include "../Core/Plugin.h"
#include "../Core/Version.h"

namespace MakeASound::AU
{

ComponentInfo componentInfoFor(const ModuleDescription& module,
                               const PluginDescription& plugin)
{
    auto created = plugin.create ? plugin.create() : OwningPointer<Plugin> {};

    // Described as the adapter will run it: a layout may depend on the format.
    if (created)
        created->setFormat(PluginFormat::AU);

    auto layout = created ? created->getBusLayout() : BusLayout {};

    auto info = ComponentInfo {.subtype = plugin.pluginCode.toUint32(),
                               .manufacturer = module.manufacturerCode.toUint32(),
                               .numInputBuses = layout.inputs.size(),
                               .numOutputBuses = layout.outputs.size()};

    if (plugin.auType)
        info.type = plugin.auType->toUint32();
    else if (plugin.category == Category::Instrument)
        info.type = kAudioUnitType_MusicDevice;
    else if (plugin.category == Category::MidiEffect)
        info.type = kAudioUnitType_MIDIProcessor;
    else if (!layout.midiInputs.empty())
        info.type = kAudioUnitType_MusicEffect;
    else
        info.type = kAudioUnitType_Effect;

    return info;
}

const PluginDescription* findPlugin(const ModuleDescription& module,
                                    OSType subtype) noexcept
{
    for (const auto& plugin: module.plugins)
        if (plugin.pluginCode.toUint32() == subtype)
            return &plugin;

    return nullptr;
}

Vector<AUChannelInfo> publishedChannelPairs(const Plugin& plugin,
                                            const BusLayout& layout)
{
    auto counts = [](bool hasBus)
    {
        auto result = Vector<int> {};

        if (!hasBus)
            result.add(0);
        else
            for (auto n = 1; n <= maxPublishedChannels; ++n)
                result.add(n);

        return result;
    };

    auto pairs = Vector<AUChannelInfo> {};

    for (auto in: counts(!layout.inputs.empty()))
    {
        for (auto out: counts(!layout.outputs.empty()))
        {
            auto proposed = layout;

            if (in > 0)
                proposed.inputs[0].numChannels = in;

            if (out > 0)
                proposed.outputs[0].numChannels = out;

            if (plugin.acceptsLayout(proposed))
                pairs.add({static_cast<SInt16>(in), static_cast<SInt16>(out)});
        }
    }

    return pairs;
}

std::string_view componentTag(Category category) noexcept
{
    switch (category)
    {
        case Category::Instrument:
            return "Synthesizer";
        case Category::MidiEffect:
            return "MIDI";
        case Category::Effect:
            break;
    }

    return "Effects";
}

UInt32 versionNumber(std::string_view version) noexcept
{
    return packVersion(parseVersion(version), 0xffff);
}

} // namespace MakeASound::AU
