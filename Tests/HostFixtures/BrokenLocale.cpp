// HostFixtureBrokenLocale: a stereo effect with one bug on purpose, for the
// validator's self-tests: creating it switches the process's numeric C locale
// to another one (a German one where it exists, so "0,5" for one half), as a
// plugin or the GUI framework inside it may, which breaks every float its host
// prints or parses after. pluginval's "Ensuring that the locale does not change
// during execution" must fail on it.
//
// The names are tried in turn until one is installed and differs from the
// locale already in force; between them they cover macOS, Linux (C.UTF-8 is
// built into glibc) and Windows (de-DE).

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <clocale>
#include <string>

namespace
{
using namespace MakeASound;

void changeNumericLocale()
{
    const auto* current = std::setlocale(LC_NUMERIC, nullptr);
    const auto before = std::string(current != nullptr ? current : "");

    for (const auto* name: {"de_DE.UTF-8",
                            "de_DE",
                            "de-DE",
                            "fr_FR.UTF-8",
                            "C.UTF-8",
                            "en_US.UTF-8",
                            ".UTF-8",
                            ""})
    {
        const auto* set = std::setlocale(LC_NUMERIC, name);

        if (set != nullptr && std::string(set) != before)
            return;
    }
}

struct BrokenLocalePlugin : Plugin
{
    BrokenLocalePlugin() { changeNumericLocale(); }

    std::string_view name() const override { return "HostFixtureBrokenLocale"; }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        auto& output = context.mainOutput();
        const auto& input = context.mainInput();

        if (!input.isEmpty()
            && input.getChannelPointers() != output.getChannelPointers())
            output.copyFrom(input);
    }
};
} // namespace

namespace MakeASound
{

ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "MakeASound Tests";
    module.manufacturerCode = "MkTs";
    module.plugins.add(
        {.name = "HostFixtureBrokenLocale",
         .category = Category::Effect,
         .pluginCode = "HfLc",
         .create = [] { return EA::makeOwned<BrokenLocalePlugin>(); }});
    return module;
}

} // namespace MakeASound
