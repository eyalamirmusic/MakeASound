#include "ToolOptions.h"

#include <MakeASound/Validator/CoreTests.h>

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Strings.h>

namespace MakeASound::MSValidator
{

namespace Strings = eacp::Strings;

std::string_view toString(RunMode mode) noexcept
{
    switch (mode)
    {
        case RunMode::perTest:
            return "per-test";
        case RunMode::perPlugin:
            return "per-plugin";
        case RunMode::inProcess:
            return "in-process";
    }

    return "per-test";
}

std::optional<RunMode> runModeNamed(std::string_view name)
{
    for (auto mode: {RunMode::perTest, RunMode::perPlugin, RunMode::inProcess})
        if (Strings::equalsCaseInsensitive(toString(mode), name))
            return mode;

    return std::nullopt;
}

Vector<std::string> splitList(std::string_view text, char separator)
{
    auto items = Vector<std::string>();

    for (const auto& part: Strings::split(text, separator))
    {
        auto item = Strings::trim(part);

        if (!item.empty())
            items.add(std::move(item));
    }

    return items;
}

std::optional<std::int64_t> parseSeed(std::string_view text)
{
    const auto trimmed = Strings::trim(text);
    auto view = std::string_view(trimmed);

    if (view.starts_with("0x") || view.starts_with("0X"))
    {
        const auto value = Strings::parseHex(view.substr(2));

        if (!value.has_value() || view.size() == 2)
            return std::nullopt;

        return static_cast<std::int64_t>(*value);
    }

    return Strings::tryParse<std::int64_t>(view);
}

std::optional<Vector<double>> parseNumberList(std::string_view text)
{
    auto numbers = Vector<double>();

    for (const auto& item: splitList(text))
    {
        const auto value = Strings::tryParse<double>(item);

        if (!value.has_value() || *value <= 0.0)
            return std::nullopt;

        numbers.add(*value);
    }

    if (numbers.empty())
        return std::nullopt;

    return numbers;
}

std::optional<Vector<int>> parseWholeNumberList(std::string_view text)
{
    auto numbers = Vector<int>();

    for (const auto& item: splitList(text))
    {
        const auto value = Strings::tryParse<int>(item);

        if (!value.has_value() || *value <= 0)
            return std::nullopt;

        numbers.add(*value);
    }

    if (numbers.empty())
        return std::nullopt;

    return numbers;
}

Vector<std::string> parseDisabledTests(std::string_view text)
{
    const auto path = eacp::FilePath(text);

    if (text.empty() || !eacp::Files::isFile(path))
        return splitList(text);

    auto names = Vector<std::string>();
    const auto file = eacp::Files::readFile(path);

    for (const auto& line: splitList(file, '\n'))
        if (!line.starts_with('#'))
            names.add(line);

    return names;
}

std::optional<ExternalSelection> parseExternals(std::string_view text)
{
    auto selection =
        ExternalSelection {.auval = false, .aaxval = false, .vst3Validator = false};

    for (const auto& item: splitList(text))
    {
        if (Strings::equalsCaseInsensitive(item, "auval"))
            selection.auval = true;
        else if (Strings::equalsCaseInsensitive(item, "aaxval"))
            selection.aaxval = true;
        else if (Strings::equalsCaseInsensitive(item, "vst3validator")
                 || Strings::equalsCaseInsensitive(item, vst3ValidatorTestName))
            selection.vst3Validator = true;
        else if (!Strings::equalsCaseInsensitive(item, "none"))
            return std::nullopt;
    }

    return selection;
}

Vector<std::string> validTestNames()
{
    auto names = Vector<std::string>();

    for (const auto& test: Validator::coreTests())
        names.add(test.name);

    names.add(std::string(auvalTestName));
    names.add(std::string(aaxvalTestName));
    names.add(std::string(vst3ValidatorTestName));
    return names;
}

std::string resolveTestNames(Vector<std::string>& names)
{
    if (names.empty())
        return {};

    const auto valid = validTestNames();

    for (auto& name: names)
    {
        auto found = false;

        for (const auto& candidate: valid)
        {
            if (Strings::equalsCaseInsensitive(candidate, name))
            {
                name = candidate;
                found = true;
                break;
            }
        }

        if (!found)
            return "--tests names no test '" + name
                   + "'; the tests are: " + Strings::join(valid, ", ");
    }

    return {};
}

bool isSelected(const ToolOptions& options, std::string_view name)
{
    if (options.tests.empty())
        return true;

    for (const auto& test: options.tests)
        if (test == name)
            return true;

    return false;
}

} // namespace MakeASound::MSValidator
