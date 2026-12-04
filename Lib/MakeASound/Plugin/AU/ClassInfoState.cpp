#include "ClassInfoState.h"

namespace MakeASound::AU
{

namespace
{
// JUCE_STATE_DICTIONARY_KEY (juce_audio_processors_headless/format_types/
// juce_AU_Shared.h): where a JUCE build's AU v2 and AUv3 keep their state.
const auto juceStateKey = CFSTR("jucePluginState");

// TAMBERPLUG_AU_STATE_KEY (Plug's Lib/TamberPlug/AU/Adapter.cpp).
const auto tamberPlugStateKey = CFSTR("TamberPlugState");

std::optional<std::string> readData(CFDictionaryRef dictionary, CFStringRef key)
{
    auto value = CFDictionaryGetValue(dictionary, key);

    if (value == nullptr || CFGetTypeID(value) != CFDataGetTypeID())
        return std::nullopt;

    auto* data = static_cast<CFDataRef>(value);
    return std::string(reinterpret_cast<const char*>(CFDataGetBytePtr(data)),
                       static_cast<size_t>(CFDataGetLength(data)));
}

std::optional<std::string> readNonEmptyData(CFDictionaryRef dictionary,
                                            CFStringRef key)
{
    auto bytes = readData(dictionary, key);
    return bytes && !bytes->empty() ? bytes : std::nullopt;
}
} // namespace

CFStringRef classInfoStateKey() noexcept
{
    return CFSTR("MakeASoundState");
}

void ClassInfoState::loadInto(PluginWrapper& wrapper, StateContext context) const
{
    if (!foreign)
        wrapper.loadState(bytes, context);
    else
        wrapper.loadForeignState(
            {.origin = *foreign, .bytes = bytes, .context = context});
}

std::optional<ClassInfoState> readClassInfoState(CFPropertyListRef classInfo,
                                                 ForeignOrigin juceOrigin)
{
    if (classInfo == nullptr || CFGetTypeID(classInfo) != CFDictionaryGetTypeID())
        return std::nullopt;

    auto* dictionary = static_cast<CFDictionaryRef>(classInfo);

    if (auto document = readData(dictionary, classInfoStateKey()))
        return ClassInfoState {.bytes = std::move(*document)};

    if (auto juce = readNonEmptyData(dictionary, juceStateKey))
        return ClassInfoState {.bytes = std::move(*juce), .foreign = juceOrigin};

    if (auto plug = readNonEmptyData(dictionary, tamberPlugStateKey))
        return ClassInfoState {.bytes = std::move(*plug),
                               .foreign = ForeignOrigin::TamberPlugAU};

    return std::nullopt;
}

} // namespace MakeASound::AU
