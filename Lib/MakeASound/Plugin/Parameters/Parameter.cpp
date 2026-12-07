#include "Parameter.h"
#include "../../Common/Text.h"

#include <eacp/Core/Utils/Format.h>

#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace MakeASound
{
namespace
{
float clampUnit(float value) noexcept
{
    return value < 0.f ? 0.f : (value > 1.f ? 1.f : value);
}

} // namespace

Parameter::Parameter(std::string_view nameToUse, ParameterOptions options)
    : paramName(nameToUse)
    , paramId(options.id.empty() ? nameToUse : options.id)
    , paramShortName(options.shortName)
    , paramLabel(options.label)
    , automatable(options.automatable)
    , bypass(options.bypass)
    , sessionOnly(options.sessionOnly)
    , persistent(options.persistent)
    , moveReports(options.reportsPluginMoves)
    , hostId(options.hostId)
    , hint(options.versionHint)
    , paramHostKey(options.hostKey.empty() ? std::string_view {paramId}
                                           : options.hostKey)
    , paramAAXId(options.aaxId)
{
}

void Parameter::setDisplayInfo(std::string_view nameToUse,
                               std::string_view shortNameToUse,
                               std::string_view labelToUse)
{
    paramName = nameToUse;
    paramShortName = shortNameToUse;
    paramLabel = labelToUse;
}

float Parameter::roundToIndex(float plain) noexcept
{
    // Half to even under the default rounding mode, as juce::roundToInt's
    // magic-number addition, and through an integer, so -0.4 gives +0 as JUCE's
    // does; a NaN passes through for setValue to drop.
    if (!std::isfinite(plain))
        return plain;

    return static_cast<float>(std::lrint(static_cast<double>(plain)));
}

float Parameter::indexToNormalized(float plain) const noexcept
{
    auto low = minValue();
    auto high = maxValue();

    if (high <= low)
        return 0.f;

    auto snapped = roundToIndex(plain < low ? low : (high < plain ? high : plain));
    return clampUnit((snapped - low) / (high - low));
}

float Parameter::indexToPlain(float normalized) const noexcept
{
    auto low = minValue();
    auto high = maxValue();
    auto proportion = clampUnit(normalized);
    auto plain = proportion * (high - low) + low;

    plain = plain < low ? low : (high < plain ? high : plain);
    return roundToIndex(plain);
}

void Parameter::setNormalized(float normalized) noexcept
{
    setValue(toPlain(normalized));
}

float Parameter::getNormalized() const noexcept
{
    return toNormalized(getValue());
}

float Parameter::toNormalized(float plain) const noexcept
{
    auto low = minValue();
    auto high = maxValue();

    if (high == low)
        return 0.f;

    return clampUnit((plain - low) / (high - low));
}

float Parameter::toPlain(float normalized) const noexcept
{
    auto position = clampUnit(normalized);

    if (auto steps = numSteps(); steps > 0)
        position = std::round(position * static_cast<float>(steps))
                   / static_cast<float>(steps);

    return minValue() + position * (maxValue() - minValue());
}

std::string Parameter::valueToText(float plain) const
{
    auto text = formatNumber("{:.2f}", plain);

    if (text.find('.') != std::string::npos)
    {
        while (text.back() == '0')
            text.pop_back();

        if (text.back() == '.')
            text.pop_back();
    }

    if (!label().empty())
        text += ' ' + label();

    return text;
}

float Parameter::textToValue(std::string_view text) const
{
    return parseNumber(text).value_or(defaultValue());
}

std::string Parameter::toStateText() const
{
    return shortestText(getValue());
}

bool Parameter::fromStateText(std::string_view text)
{
    auto parsed = parseNumber(text);

    if (!parsed || !std::isfinite(*parsed))
        return false;

    setValue(*parsed);
    return true;
}

std::optional<float> Parameter::parseNumber(std::string_view text)
{
    auto terminated = std::string {Text::trimmed(text)};
    auto* end = static_cast<char*>(nullptr);

    errno = 0;
    auto value = std::strtof(terminated.c_str(), &end);

    if (end == terminated.c_str() || errno != 0)
        return std::nullopt;

    return value;
}

std::string Parameter::formatNumber(std::string_view pattern, float value)
{
    return eacp::Strings::format(pattern, value);
}

std::string Parameter::shortestText(float value)
{
    return eacp::Strings::shortestRoundTrip(value);
}

} // namespace MakeASound
