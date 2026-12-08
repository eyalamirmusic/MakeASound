// HostFixtureBrokenDiscrete: a stereo effect with one bug on purpose, for the
// validator's self-tests: a switch that keeps whatever normalised value a host
// sends it (0.3 stays 0.3) and saves only its step, and whose load writes the
// step only when it differs from the one the value reads as, keeping the raw
// value otherwise. That is JUCE's AudioParameterBool assigned its own saved
// state (https://forum.juce.com/t/50971), the bug "Discrete parameter state
// restoration" exists for: restored from 0.3 the switch reads
// 0.3, restored from 0.7 it reads 0, though both restored the same state.
//
//   Mode        a choice, ordinary
//   Enabled     a bool, ordinary
//   Raw Switch  the bug
//
// "Discrete parameter state restoration" must fail on it, naming Raw Switch
// alone. "Plugin state restoration" passes: there the switch is set to the
// value "Plugin state" left it at, so both restores start from the same value.

#include <MakeASound/Plugin/MakeASoundPlugin.h>

#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <string_view>

namespace
{
using namespace MakeASound;

class RawSwitch : public Parameter
{
public:
    explicit RawSwitch(std::string_view nameToUse)
        : Parameter(nameToUse, {})
    {
    }

    float minValue() const noexcept override { return 0.f; }
    float maxValue() const noexcept override { return 1.f; }
    float defaultValue() const noexcept override { return 0.f; }
    int numSteps() const noexcept override { return 1; }
    bool isDiscrete() const noexcept override { return true; }
    bool isBoolean() const noexcept override { return true; }

    // Not snapped: the raw value is kept.
    float toPlain(float normalized) const noexcept override
    {
        return std::clamp(normalized, 0.f, 1.f);
    }

    void setValue(float plain) noexcept override
    {
        if (std::isfinite(plain))
            value.store(std::clamp(plain, 0.f, 1.f), std::memory_order_relaxed);
    }

    float getValue() const noexcept override
    {
        return value.load(std::memory_order_relaxed);
    }

    std::string valueToText(float plain) const override
    {
        return plain >= 0.5f ? "On" : "Off";
    }

    // Text, so a load reaches fromStateText (a JSON bool would be a setValue).
    StateFormat stateFormat() const noexcept override { return StateFormat::Text; }

    std::string toStateText() const override { return isOn() ? "true" : "false"; }

    // The bug: the step is written only when it changes.
    bool fromStateText(std::string_view text) override
    {
        const auto word = eacp::Strings::trimmedView(text);
        const auto on = eacp::Strings::equalsCaseInsensitive(word, "true");

        if (!on && !eacp::Strings::equalsCaseInsensitive(word, "false"))
            return false;

        if (on != isOn())
            setValue(on ? 1.f : 0.f);

        return true;
    }

private:
    bool isOn() const noexcept { return getValue() >= 0.5f; }

    std::atomic<float> value {0.f};
};

struct BrokenDiscreteParams : ParameterGroup
{
    BrokenDiscreteParams() { add(mode, enabled, rawSwitch); }

    ChoiceParam mode {"Mode", {"One", "Two", "Three", "Four"}, 0};
    BoolParam enabled {"Enabled", false};
    RawSwitch rawSwitch {"Raw Switch"};
};

struct BrokenDiscretePlugin : StatePlugin<State<BrokenDiscreteParams>>
{
    std::string_view name() const override { return "HostFixtureBrokenDiscrete"; }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        const auto& input = context.mainInput();
        auto& output = context.mainOutput();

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
        {.name = "HostFixtureBrokenDiscrete",
         .category = Category::Effect,
         .pluginCode = "HfBd",
         .create = [] { return EA::makeOwned<BrokenDiscretePlugin>(); }});
    return module;
}

} // namespace MakeASound
