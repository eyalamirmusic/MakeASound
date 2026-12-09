#include "Parameter.h"

#include "../../Common/Math.h"
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <cmath>

namespace MakeASound
{
namespace
{
using Math::clampUnit;

bool canBePartOfANumber(char c) noexcept
{
    return eacp::Strings::isAsciiAlphanumeric(c) || c == '.' || c == '+' || c == '-'
           || c == '(' || c == ')' || c == '_';
}

int numberCandidateLength(std::string_view text) noexcept
{
    auto length = 0;

    while (length < (int) text.size() && canBePartOfANumber(text[length]))
        ++length;

    return length;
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
    auto number = eacp::Strings::trimmedView(text);

    if (number.starts_with('+') && !number.starts_with("+-"))
        number.remove_prefix(1);

    for (auto length = numberCandidateLength(number); length > 0; --length)
        if (auto value = eacp::Strings::tryParse<float>(number.substr(0, length)))
            return value;

    return std::nullopt;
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
