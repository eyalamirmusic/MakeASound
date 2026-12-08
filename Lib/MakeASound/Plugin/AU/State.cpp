#include "State.h"
#include "ClassInfoState.h"

namespace MakeASound::AU
{

namespace
{
// kAUPresetVersionKey, which AudioUnitUtilities.h spells without CFSTR.
const auto versionKey = CFSTR("version");

// kAUPresetDataKey: the SDK's parameter values, by element and id.
const auto dataKey = CFSTR("data");

bool isDictionary(CFPropertyListRef list) noexcept
{
    return list != nullptr && CFGetTypeID(list) == CFDictionaryGetTypeID();
}
} // namespace

void writeState(CFPropertyListRef classInfo, std::string_view document)
{
    if (!isDictionary(classInfo))
        return;

    auto data = eacp::CFRef<CFDataRef>(
        CFDataCreate(kCFAllocatorDefault,
                     reinterpret_cast<const UInt8*>(document.data()),
                     static_cast<CFIndex>(document.size())));

    // The SDK builds ClassInfo as a mutable dictionary and hands it over as const.
    auto* dictionary =
        const_cast<CFMutableDictionaryRef>(static_cast<CFDictionaryRef>(classInfo));
    CFDictionarySetValue(dictionary, classInfoStateKey(), data.get());
}

CFOwnedPropertyList copyWithStateVersionZero(CFPropertyListRef classInfo)
{
    if (!isDictionary(classInfo))
        return {};

    auto* dictionary = static_cast<CFDictionaryRef>(classInfo);
    auto* version = CFDictionaryGetValue(dictionary, versionKey);
    auto number = SInt32 {};

    if (version == nullptr || CFGetTypeID(version) != CFNumberGetTypeID()
        || !CFNumberGetValue(
            static_cast<CFNumberRef>(version), kCFNumberSInt32Type, &number)
        || number != 1)
        return {};

    auto* copy = CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, dictionary);
    auto zero = SInt32 {0};
    auto zeroNumber = eacp::CFRef<CFNumberRef>(
        CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &zero));
    CFDictionarySetValue(copy, versionKey, zeroNumber.get());

    return CFOwnedPropertyList {copy};
}

CFOwnedPropertyList copyWithoutParameterData(CFPropertyListRef classInfo)
{
    if (!isDictionary(classInfo))
        return {};

    auto zeroed = copyWithStateVersionZero(classInfo);
    auto* source = static_cast<CFDictionaryRef>(zeroed ? zeroed.get() : classInfo);
    auto* copy = CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, source);
    CFDictionaryRemoveValue(copy, dataKey);

    return CFOwnedPropertyList {copy};
}

} // namespace MakeASound::AU
