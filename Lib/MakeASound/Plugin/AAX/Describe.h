#pragma once

#include "AAXCommon.h"
#include "ModuleId.h"
#include "../Core/Description.h"
#include "../../Audio/BusLayout.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace MakeASound::AAX
{

// One component's main-bus pair.
struct StemPair
{
    AAX_EStemFormat input = AAX_eStemFormat_None;
    AAX_EStemFormat output = AAX_eStemFormat_None;
};

// Append-only: by default a component's native id is the plugin's code plus its
// index here, so an id once shipped never changes.
std::span<const StemPair> stemPairs() noexcept;

// aaxNativeIdFor() (Core/Identity.h) over the pair's channel counts: the
// description's hook, JUCE's 'jcaa' derivation under a JUCE scheme, or the code
// plus the index.
uint32_t nativePluginId(const PluginDescription& plugin, int stemIndex);

// The AAX_EPlugInCategory bits for the description's aaxCategory.
uint32_t categoryFor(const PluginDescription& plugin) noexcept;

// A non-main output bus carried as an AAX aux output stem.
struct AuxStem
{
    bool operator==(const AuxStem&) const = default;

    // Its index in BusLayout::outputs.
    int bus = 0;
    AAX_EStemFormat format = AAX_eStemFormat_None;
};

// The mono and stereo buses past the main one, in bus order, up to 256 channels.
Vector<AuxStem> auxOutputStems(const BusLayout& layout);

// The declared layout with its main buses at the pair's channel counts, or none
// when the pair does not fit its shape: an input stem without an input bus, or
// none with one. Only the buses auxOutputStems() carries are active by default.
std::optional<BusLayout> layoutFor(const BusLayout& declared, StemPair pair);

// An aux output stem the host accepted for a component.
struct AcceptedAuxStem
{
    bool operator==(const AcceptedAuxStem&) const = default;

    int bus = 0;
    int numChannels = 0;

    // Its first channel's index in AlgorithmContext::outputs.
    int offset = 0;
};

// What the last describeEffects() recorded for this component and plugin class.
Vector<AcceptedAuxStem> acceptedAuxStems(std::string_view effectId,
                                         const Plugin& plugin,
                                         AAX_EStemFormat input,
                                         AAX_EStemFormat output);

int channelCount(AAX_EStemFormat format) noexcept;

// The plugin whose aaxEffectIdFor(bundleId, plugin) (Core/Identity.h) is the
// effect id, the first when two share it; null when none is.
const PluginDescription* findPlugin(const ModuleDescription& module,
                                    std::string_view bundleId,
                                    std::string_view effectId);

// One effect per plugin, one component per stem pair its plugin accepts.
// Constructs each plugin once to read its layout, its bypass and whether it has
// an editor, which decides whether its GUI proc is registered.
AAX_Result describeEffects(AAX_ICollection& collection,
                           const ModuleDescription& module,
                           std::string_view bundleId,
                           std::string_view packageName);

} // namespace MakeASound::AAX
