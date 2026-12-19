#include "Describe.h"
#include "Adapter.h"
#include "AlgorithmContext.h"
#include "View.h"
#include "../Core/Identity.h"
#include "../Core/Plugin.h"
#include "../Core/Version.h"

#include <AAX_Exception.h>

#include <mutex>
#include <string>
#include <typeindex>
#include <vector>

namespace MakeASound::AAX
{

namespace
{

constexpr StemPair allStemPairs[] = {
    {AAX_eStemFormat_Mono, AAX_eStemFormat_Mono},
    {AAX_eStemFormat_Mono, AAX_eStemFormat_Stereo},
    {AAX_eStemFormat_Stereo, AAX_eStemFormat_Stereo},
    {AAX_eStemFormat_None, AAX_eStemFormat_Mono},
    {AAX_eStemFormat_None, AAX_eStemFormat_Stereo},
};

struct ComponentStems
{
    std::string effectId;
    std::type_index pluginType = typeid(void);
    AAX_EStemFormat input = AAX_eStemFormat_None;
    AAX_EStemFormat output = AAX_eStemFormat_None;
    Vector<AcceptedAuxStem> stems;
};

// Written at describe and read at EffectInit, on the host's main thread.
struct AcceptedRecord
{
    std::mutex lock;
    std::vector<ComponentStems> components;
};

AcceptedRecord& acceptedRecord()
{
    static auto record = AcceptedRecord {};
    return record;
}

void recordAcceptedStems(ComponentStems component)
{
    auto& record = acceptedRecord();
    auto lock = std::lock_guard(record.lock);
    record.components.push_back(std::move(component));
}

// Stops at the first stem the host refuses. An unnamed bus is "Aux <bus index>".
Vector<AcceptedAuxStem> addAuxOutputStems(AAX_IComponentDescriptor& component,
                                          const BusLayout& layout)
{
    auto accepted = Vector<AcceptedAuxStem> {};
    auto offset = layout.getMainOutputChannels();

    for (const auto& stem: auxOutputStems(layout))
    {
        auto name = layout.outputs[stem.bus].name;

        if (name.empty())
            name = "Aux " + std::to_string(stem.bus);

        auto result = component.AddAuxOutputStem(
            AAX_FIELD_INDEX(AlgorithmContext, outputs), stem.format, name.c_str());

        if (result != AAX_SUCCESS)
            break;

        auto width = channelCount(stem.format);
        accepted.add({stem.bus, width, offset});
        offset += width;
    }

    return accepted;
}

uint32_t packageVersion(std::string_view version) noexcept
{
    return packVersion(parseVersion(version), 0xff);
}

// Pro Tools picks the longest name that fits where it shows one.
void addNames(AAX_IEffectDescriptor& effect, std::string_view name)
{
    auto checked = AAX_CheckedResult {};
    auto full = std::string(name);
    checked = effect.AddName(full.c_str());

    for (auto length: {31, 15, 7, 4})
    {
        if (static_cast<int>(name.size()) <= length)
            continue;

        auto shorter = std::string(name.substr(0, size_t(length)));
        checked = effect.AddName(shorter.c_str());
    }
}

void describeComponent(AAX_IEffectDescriptor& effect,
                       const ModuleDescription& module,
                       const PluginDescription& plugin,
                       const BusLayout& layout,
                       std::string_view effectId,
                       std::type_index pluginType,
                       int stemIndex,
                       bool canBypass)
{
    auto checked = AAX_CheckedResult {};
    auto* component = effect.NewComponentDescriptor();

    if (component == nullptr)
        checked = AAX_ERROR_NULL_OBJECT;

    auto pair = allStemPairs[stemIndex];
    auto name = std::string(plugin.name);

    checked = component->AddAudioIn(AAX_FIELD_INDEX(AlgorithmContext, inputs));
    checked = component->AddAudioOut(AAX_FIELD_INDEX(AlgorithmContext, outputs));
    auto accepted = addAuxOutputStems(*component, layout);
    checked = component->AddAudioBufferLength(
        AAX_FIELD_INDEX(AlgorithmContext, numSamples));
    checked = component->AddClock(AAX_FIELD_INDEX(AlgorithmContext, clock));

    // A field with no node still gets a port, so the context has no gaps.
    auto midiNode = [&](AAX_CFieldIndex field, AAX_EMIDINodeType type, bool wanted)
    {
        if (wanted)
            checked = component->AddMIDINode(field, type, name.c_str(), 0xffff);
        else
            checked = component->AddPrivateData(
                field, sizeof(float), AAX_ePrivateDataOptions_DefaultOptions);
    };

    midiNode(AAX_FIELD_INDEX(AlgorithmContext, midiIn),
             AAX_eMIDINodeType_LocalInput,
             !layout.midiInputs.empty());
    midiNode(AAX_FIELD_INDEX(AlgorithmContext, midiOut),
             AAX_eMIDINodeType_LocalOutput,
             !layout.midiOutputs.empty());

    checked = component->AddMIDINode(AAX_FIELD_INDEX(AlgorithmContext, transport),
                                     AAX_eMIDINodeType_Transport,
                                     "Transport",
                                     0xffff);

    checked =
        component->AddPrivateData(AAX_FIELD_INDEX(AlgorithmContext, privateData),
                                  sizeof(PrivateData),
                                  AAX_ePrivateDataOptions_DefaultOptions);

    // Buffered: each buffer gets the newest state stamped at or before it.
    checked =
        component->AddDataInPort(AAX_FIELD_INDEX(AlgorithmContext, parameterState),
                                 sizeof(int64_t),
                                 AAX_eDataInPortType_Buffered);

    auto* properties = component->NewPropertyMap();

    if (properties == nullptr)
        checked = AAX_ERROR_NULL_OBJECT;

    auto property = [&](AAX_EProperty id, AAX_CPropertyValue value)
    { checked = properties->AddProperty(id, value); };

    property(AAX_eProperty_ManufacturerID,
             AAX_CPropertyValue(module.manufacturerCode.toUint32()));
    property(AAX_eProperty_ProductID,
             AAX_CPropertyValue(plugin.pluginCode.toUint32()));
    property(AAX_eProperty_PlugInID_Native,
             AAX_CPropertyValue(nativePluginId(plugin, stemIndex)));
    // Pro Tools drops a component whose input stem is None, so a no-input one
    // publishes its output stem, as JUCE does; the adapter ignores that input.
    auto input = pair.input == AAX_eStemFormat_None ? pair.output : pair.input;
    property(AAX_eProperty_InputStemFormat, input);
    property(AAX_eProperty_OutputStemFormat, pair.output);
    property(AAX_eProperty_CanBypass, canBypass);
    property(AAX_eProperty_UsesTransport, true);
    property(AAX_eProperty_Constraint_Location,
             AAX_eConstraintLocationMask_DataModel);
    property(AAX_eProperty_Constraint_Topology, AAX_eConstraintTopology_Monolithic);
    property(AAX_eProperty_Constraint_MultiMonoSupport, false);

    checked = component->AddProcessProc_Native(processProc, properties);
    checked = effect.AddComponent(component);
    recordAcceptedStems(
        {std::string(effectId), pluginType, input, pair.output, accepted});
}

// False when the plugin accepts no stem pair, and then nothing is added.
bool describeEffect(AAX_ICollection& collection,
                    const ModuleDescription& module,
                    const PluginDescription& plugin,
                    std::string_view bundleId)
{
    // Described as the adapter will run it: a layout may depend on the format.
    setCurrentPluginFormat(PluginFormat::AAX);
    auto instance = plugin.create();
    instance->setFormat(PluginFormat::AAX);
    auto declared = instance->getBusLayout();

    auto accepted = Vector<std::pair<int, BusLayout>> {};

    for (auto i = 0; i < static_cast<int>(std::size(allStemPairs)); ++i)
        if (auto layout = layoutFor(declared, allStemPairs[i]))
            if (instance->acceptsLayout(*layout))
                accepted.add({i, *layout});

    if (accepted.empty())
        return false;

    auto checked = AAX_CheckedResult {};
    auto* effect = collection.NewDescriptor();

    if (effect == nullptr)
        checked = AAX_ERROR_NULL_OBJECT;

    addNames(*effect, plugin.name);
    checked = effect->AddCategory(categoryFor(plugin));

    auto* properties = effect->NewPropertyMap();

    if (properties == nullptr)
        checked = AAX_ERROR_NULL_OBJECT;

    checked = properties->AddProperty(AAX_eProperty_RequiresChunkCallsOnMainThread,
                                      plugin.aaxChunkCallsOnMainThread);
    checked = effect->SetProperties(properties);

    // The adapter's wrapper adds a bypass to an effect that has none, and under
    // a JUCE scheme to any plugin that has none.
    auto canBypass =
        instance->parameters().bypassIndex() >= 0
        || PluginWrapper::addsBypass(*instance, parameterIdentityFor(plugin));

    auto id = aaxEffectIdFor(bundleId, plugin);
    const Plugin& created = *instance;
    auto pluginType = std::type_index(typeid(created));

    for (auto& [index, layout]: accepted)
        describeComponent(
            *effect, module, plugin, layout, id, pluginType, index, canBypass);

    checked = effect->AddProcPtr(reinterpret_cast<void*>(&Adapter::create),
                                 kAAX_ProcPtrID_Create_EffectParameters);

    // A plugin with no editor at all registers no GUI, and Pro Tools shows its
    // own controls.
    if (hasAAXView() && instance->hasEditor())
        checked = effect->AddProcPtr(reinterpret_cast<void*>(&createAAXView),
                                     kAAX_ProcPtrID_Create_EffectGUI);

    checked = collection.AddEffect(id.c_str(), effect);
    return true;
}

} // namespace

std::span<const StemPair> stemPairs() noexcept
{
    return allStemPairs;
}

uint32_t nativePluginId(const PluginDescription& plugin, int stemIndex)
{
    auto pair = allStemPairs[stemIndex];
    return aaxNativeIdFor(
        plugin,
        AAXStems {channelCount(pair.input), channelCount(pair.output), stemIndex});
}

uint32_t categoryFor(const PluginDescription& plugin) noexcept
{
    switch (plugin.aaxCategory)
    {
        case AAXCategory::EQ:
            return AAX_ePlugInCategory_EQ;
        case AAXCategory::Dynamics:
            return AAX_ePlugInCategory_Dynamics;
        case AAXCategory::PitchShift:
            return AAX_ePlugInCategory_PitchShift;
        case AAXCategory::Reverb:
            return AAX_ePlugInCategory_Reverb;
        case AAXCategory::Delay:
            return AAX_ePlugInCategory_Delay;
        case AAXCategory::Modulation:
            return AAX_ePlugInCategory_Modulation;
        case AAXCategory::Harmonic:
            return AAX_ePlugInCategory_Harmonic;
        case AAXCategory::NoiseReduction:
            return AAX_ePlugInCategory_NoiseReduction;
        case AAXCategory::Dither:
            return AAX_ePlugInCategory_Dither;
        case AAXCategory::SoundField:
            return AAX_ePlugInCategory_SoundField;
        case AAXCategory::Effect:
            return AAX_EPlugInCategory_Effect;
        case AAXCategory::Instrument:
            return AAX_ePlugInCategory_SWGenerators;
        case AAXCategory::MidiEffect:
            return AAX_EPlugInCategory_MIDIEffect;
        case AAXCategory::Default:
            break;
    }

    return plugin.category == Category::Effect ? AAX_EPlugInCategory_Effect
                                               : AAX_ePlugInCategory_SWGenerators;
}

int channelCount(AAX_EStemFormat format) noexcept
{
    return format == AAX_eStemFormat_None ? 0
                                          : AAX_STEM_FORMAT_CHANNEL_COUNT(format);
}

std::optional<BusLayout> layoutFor(const BusLayout& declared, StemPair pair)
{
    auto hasInputStem = pair.input != AAX_eStemFormat_None;

    if (hasInputStem == declared.inputs.empty() || declared.outputs.empty())
        return std::nullopt;

    auto layout = declared;

    if (hasInputStem)
        layout.inputs[0].numChannels = channelCount(pair.input);

    layout.outputs[0].numChannels = channelCount(pair.output);

    for (auto bus = 1; bus < layout.outputs.size(); ++bus)
        layout.outputs[bus].activeByDefault = false;

    for (const auto& stem: auxOutputStems(layout))
        layout.outputs[stem.bus].activeByDefault = true;

    return layout;
}

Vector<AuxStem> auxOutputStems(const BusLayout& layout)
{
    // Pro Tools' limit per instance, main and aux channels together.
    constexpr auto maxOutputChannels = 256;

    auto stems = Vector<AuxStem> {};

    if (layout.outputs.empty())
        return stems;

    auto total = layout.outputs[0].numChannels;

    for (auto bus = 1; bus < layout.outputs.size(); ++bus)
    {
        auto channels = layout.outputs[bus].numChannels;

        if ((channels != 1 && channels != 2) || total + channels > maxOutputChannels)
            continue;

        stems.add(
            {bus, channels == 1 ? AAX_eStemFormat_Mono : AAX_eStemFormat_Stereo});
        total += channels;
    }

    return stems;
}

Vector<AcceptedAuxStem> acceptedAuxStems(std::string_view effectId,
                                         const Plugin& plugin,
                                         AAX_EStemFormat input,
                                         AAX_EStemFormat output)
{
    auto pluginType = std::type_index(typeid(plugin));
    auto& record = acceptedRecord();
    auto lock = std::lock_guard(record.lock);

    for (const auto& component: record.components)
        if (component.effectId == effectId && component.pluginType == pluginType
            && component.input == input && component.output == output)
            return component.stems;

    return {};
}

const PluginDescription* findPlugin(const ModuleDescription& module,
                                    std::string_view bundleId,
                                    std::string_view effectId)
{
    for (auto& plugin: module.plugins)
        if (aaxEffectIdFor(bundleId, plugin) == effectId)
            return &plugin;

    return nullptr;
}

AAX_Result describeEffects(AAX_ICollection& collection,
                           const ModuleDescription& module,
                           std::string_view bundleId,
                           std::string_view packageName)
{
    try
    {
        auto checked = AAX_CheckedResult {};
        auto described = false;

        {
            auto& record = acceptedRecord();
            auto lock = std::lock_guard(record.lock);
            record.components.clear();
        }

        for (auto& plugin: module.plugins)
            described =
                describeEffect(collection, module, plugin, bundleId) || described;

        if (!described)
            return AAX_ERROR_NULL_OBJECT;

        auto vendor = std::string(module.vendor);
        checked = collection.SetManufacturerName(vendor.c_str());

        auto package = std::string(packageName);
        checked = collection.AddPackageName(package.c_str());
        checked = collection.SetPackageVersion(packageVersion(module.version));
        return AAX_SUCCESS;
    }
    catch (const ::AAX::Exception::ResultError& error)
    {
        return error.Result();
    }
    catch (...)
    {
        return AAX_ERROR_UNKNOWN_EXCEPTION;
    }
}

} // namespace MakeASound::AAX
