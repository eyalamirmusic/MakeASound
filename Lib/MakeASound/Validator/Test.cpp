#include "Test.h"

namespace MakeASound::Validator
{

bool Test::appliesTo(PluginFormat format) const
{
    if (formats.empty())
        return true;

    for (auto candidate: formats)
        if (candidate == format)
            return true;

    return false;
}

std::string Test::describe(int strictness) const
{
    auto text = description;

    for (const auto& note: levelNotes)
        if (strictness >= note.fromLevel)
            text += (text.empty() ? "" : " ") + note.text;

    return text;
}

const Test* findTest(const Catalogue& catalogue, std::string_view name)
{
    for (const auto& test: catalogue)
        if (test.name == name)
            return &test;

    return nullptr;
}

std::string reasonNotToRun(const Test& test,
                           const Hosting::PluginDescription& plugin,
                           const Options& options)
{
    if (test.level > options.strictness)
        return "needs strictness " + std::to_string(test.level) + ", the run is at "
               + std::to_string(options.strictness);

    if (isDisabled(options, test.name))
        return "disabled";

    if (test.needsGui && options.skipGuiTests)
        return "GUI tests are skipped";

    if (!test.appliesTo(plugin.format))
        return "does not apply to this format";

    return {};
}

} // namespace MakeASound::Validator
