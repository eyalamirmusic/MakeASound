// HostFixturePrograms: a stereo effect with three factory presets, for the
// hosting suites' program cases and the validator's "Plugin programs". It
// scales its input by Gain, and each program sets Gain:
//
//   0  Unity  1.0
//   1  Half   0.5
//   2  Quiet  0.25
//
// It starts on Unity. Its state is Gain alone, and the current program follows
// Gain where Gain holds a program's value, so a state load brings back the
// program saved with it.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <array>
#include <string_view>

namespace
{
using namespace MakeASound;

struct Program
{
    std::string_view name;
    float gain = 1.f;
};

constexpr auto programs = std::array {
    Program {"Unity", 1.f}, Program {"Half", 0.5f}, Program {"Quiet", 0.25f}};

struct ProgramsParams : ParameterGroup
{
    ProgramsParams() { add(gain); }

    FloatParam gain {"Gain", 0.f, 1.f, 1.f, {.versionHint = 1}};
};

struct ProgramsPlugin : StatePlugin<State<ProgramsParams>>
{
    std::string_view name() const override { return "HostFixturePrograms"; }

    BusLayout getBusLayout() const override { return BusLayout::stereoInOut(); }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        auto& output = context.mainOutput();
        output.copyFrom(context.mainInput());
        output.applyGain(params.gain.getValue());
    }

    int numPrograms() const override { return static_cast<int>(programs.size()); }

    std::string programName(int index) const override
    {
        if (index < 0 || index >= numPrograms())
            return {};

        return std::string(programs[static_cast<size_t>(index)].name);
    }

    // The last one selected while Gain still holds its value, else the first
    // whose value Gain holds (a state load brings its program back with it),
    // else the last one selected.
    int currentProgram() const override
    {
        const auto gain = params.gain.getValue();

        if (programs[static_cast<size_t>(current)].gain == gain)
            return current;

        for (auto i = 0; i < numPrograms(); ++i)
            if (programs[static_cast<size_t>(i)].gain == gain)
                return i;

        return current;
    }

    void setCurrentProgram(int index) override
    {
        if (index < 0 || index >= numPrograms())
            return;

        current = index;
        params.gain.setValue(programs[static_cast<size_t>(index)].gain);
    }

    int current = 0;
};
} // namespace

namespace MakeASound
{

ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "MakeASound Tests";
    module.manufacturerCode = "MkTs";
    module.plugins.add({.name = "HostFixturePrograms",
                        .category = Category::Effect,
                        .pluginCode = "HfPg",
                        .create = [] { return EA::makeOwned<ProgramsPlugin>(); }});
    return module;
}

} // namespace MakeASound
