#include "BusTests.h"
#include "TestContext.h"

#include <algorithm>
#include <cstdint>
#include <string>

namespace MakeASound::Validator
{

// Named, since a unity build puts this file in one TU with the other tests,
// whose helpers share some of these names.
namespace BusTestsDetail
{
// pluginval's discrete layouts run to 32 channels; JUCE's named sets, one per
// channel count, to 8.
constexpr auto maxDiscreteChannels = 32;
constexpr auto maxNamedChannels = 8;

// Above this many audio buses "Bus layout processing" tries the starting layout
// alone, as pluginval does (3 ^ 6 = 729 combinations already).
constexpr auto maxEnumeratedBuses = 6;

// What "Bus layout processing" sets each bus to: off, mono or stereo.
constexpr int candidateChannels[] = {0, 1, 2};
constexpr auto numCandidates = 3;

constexpr auto blocksPerLayout = 4;

double firstRate(const TestContext& test)
{
    const auto& rates = test.options().sampleRates;
    return rates.empty() ? 48000.0 : rates[0];
}

int firstBlockSize(const TestContext& test)
{
    const auto& sizes = test.options().blockSizes;
    return sizes.empty() ? 512 : sizes[0];
}

// As JUCE sees a hosted bus: on with channels, and an aux bus only when it is
// active (a VST3 aux bus shipped off is a disabled one in JUCE's layout).
bool isEnabled(const Bus& bus) noexcept
{
    return bus.numChannels > 0 && (bus.isMain || bus.activeByDefault);
}

int channelsOf(const Bus& bus) noexcept
{
    return isEnabled(bus) ? bus.numChannels : 0;
}

int totalChannels(const Vector<Bus>& buses) noexcept
{
    auto total = 0;

    for (const auto& bus: buses)
        total += channelsOf(bus);

    return total;
}

// JUCE's AudioChannelSet::getDescription() of the named set with that many
// channels (namedChannelSet), or of the discrete set past those.
std::string describeChannels(int numChannels)
{
    switch (numChannels)
    {
        case 0:
            return "Disabled";
        case 1:
            return "Mono";
        case 2:
            return "Stereo";
        case 3:
            return "LCR";
        case 4:
            return "Quadraphonic";
        case 5:
            return "5.0 Surround";
        case 6:
            return "5.1 Surround";
        case 7:
            return "7.0 Surround";
        case 8:
            return "7.1 Surround";
        default:
            return "Discrete #" + std::to_string(numChannels);
    }
}

void append(std::string& list, const std::string& item)
{
    list += (list.empty() ? "" : ", ") + item;
}

std::string joined(const Vector<Bus>& buses)
{
    auto list = std::string();

    for (const auto& bus: buses)
        append(list, describeChannels(channelsOf(bus)));

    return list;
}

// pluginval's describeLayout.
std::string describeLayout(const BusLayout& layout)
{
    return "in [" + joined(layout.inputs) + "] out [" + joined(layout.outputs) + "]";
}

// pluginval's listBuses: every bus of one side, what it takes as named layouts
// and as discrete ones, in one list per kind. Here both come from the channel
// counts the bus takes (supportedChannelCounts, each count asked of
// acceptsLayout() with the rest of the layout as it is): a named layout is the
// name of a count from 1 to 8, a discrete one every count from 1 to 32.
void listBuses(TestContext& test, const Hosting::HostedPlugin& plugin, bool isInput)
{
    const auto layout = plugin.getBusLayout();
    const auto numBuses = isInput ? layout.inputs.size() : layout.outputs.size();
    auto named = std::string();
    auto discrete = std::string();

    for (auto bus = 0; bus < numBuses; ++bus)
    {
        const auto counts =
            plugin.supportedChannelCounts(isInput, bus, maxDiscreteChannels);

        for (auto count: counts)
            if (count >= 1 && count <= maxNamedChannels)
                append(named, describeChannels(count));

        for (auto count: counts)
            if (count >= 1)
                append(discrete, "Discrete #" + std::to_string(count));
    }

    test.log(isInput ? "Inputs:" : "Outputs:");
    test.log("\tNamed layouts: " + (named.empty() ? std::string("None") : named));
    test.log("\tDiscrete layouts: "
             + (discrete.empty() ? std::string("None") : discrete));
}

void logMainBuses(TestContext& test, const Hosting::HostedPlugin& plugin)
{
    const auto layout = plugin.getBusLayout();
    const auto mainIn = layout.inputs.empty() ? 0 : channelsOf(layout.inputs[0]);
    const auto mainOut = layout.outputs.empty() ? 0 : channelsOf(layout.outputs[0]);

    test.log("Main bus num input channels: " + std::to_string(mainIn));
    test.log("Main bus num output channels: " + std::to_string(mainOut));
}

// JUCE's setBusesLayout on a released instance: the layout asked of the
// plugin and, when it takes it, applied, leaving the plugin released. The
// hosting library applies a layout only through prepare(), so a layout taken
// is prepared at the given spec and released again. True when the plugin is
// in `layout` afterwards.
bool setBusesLayout(Hosting::HostedPlugin& plugin,
                    const BusLayout& layout,
                    double sampleRate,
                    int blockSize)
{
    if (!plugin.acceptsLayout(layout))
        return false;

    plugin.prepare(
        {.sampleRate = sampleRate, .maxBlockSize = blockSize, .layout = layout});
    plugin.release();
    return plugin.getBusLayout().acceptsExactly(layout);
}

// JUCE's enableAllBuses: every bus on in its layout. A bus off for want of
// channels keeps none, as there is no last layout to go back to here.
BusLayout withAllBusesEnabled(BusLayout layout)
{
    for (auto* buses: {&layout.inputs, &layout.outputs})
        for (auto& bus: *buses)
            bus.activeByDefault = true;

    return layout;
}

// JUCE's disableNonMainBuses: every bus past the first of each side off.
BusLayout withNonMainBusesDisabled(BusLayout layout)
{
    for (auto* buses: {&layout.inputs, &layout.outputs})
    {
        for (auto i = 1; i < buses->size(); ++i)
        {
            (*buses)[i].numChannels = 0;
            (*buses)[i].activeByDefault = false;
        }
    }

    return layout;
}

// pluginval's "Basic bus" (BusTests.cpp, BasicBusTest), in its order: the
// plugin released (ScopedPluginDeinitialiser), its layout kept; every bus's
// layouts listed and the main buses' channel counts logged; every bus enabled
// and then the non-main ones disabled, each only a warning when refused; the
// kept layout restored, which must succeed; the main buses logged again; and
// the plugin prepared again at the spec it had.
//
// pluginval's instance comes prepared by the tests before it, which is why its
// deinitialiser releases first; this one is prepared at the first spec for the
// same start. A layout is channel counts here, so the named layouts are the
// names of the counts a bus takes (a VST3 is asked the arrangement it has for
// each count, so 7 and 8 are its 6.1 and 7.1 Music), and the discrete ones the
// same counts: JUCE asks a discrete set of each count apart. Setting a layout
// prepares and releases the plugin (setBusesLayout above).
void basicBus(TestContext& test)
{
    auto& plugin = test.plugin();
    const auto sampleRate = firstRate(test);
    const auto blockSize = firstBlockSize(test);

    test.prepareToProcess(plugin, sampleRate, blockSize);
    plugin.release();

    const auto currentLayout = plugin.getBusLayout();

    listBuses(test, plugin, true);
    listBuses(test, plugin, false);
    logMainBuses(test, plugin);

    if (!setBusesLayout(plugin,
                        withAllBusesEnabled(plugin.getBusLayout()),
                        sampleRate,
                        blockSize))
        test.log("!!! WARNING: Enabling all buses failed");

    if (!setBusesLayout(plugin,
                        withNonMainBusesDisabled(plugin.getBusLayout()),
                        sampleRate,
                        blockSize))
        test.log("!!! WARNING: Disabling non-main buses failed");

    test.expect(setBusesLayout(plugin, currentLayout, sampleRate, blockSize),
                "Unable to restore default layout");
    logMainBuses(test, plugin);

    test.prepareToProcess(plugin, sampleRate, blockSize);
}

// pluginval's enumerateLayouts: every combination of the candidates over the
// buses, inputs first as the lowest digits, leaving out those that turn off the
// main output or, for an effect, the main input; none above maxEnumeratedBuses.
void enumerateLayouts(const BusLayout& base,
                      bool isInstrument,
                      Vector<BusLayout>& layouts)
{
    const auto numInputs = base.inputs.size();
    const auto numOutputs = base.outputs.size();
    const auto totalBuses = numInputs + numOutputs;

    if (totalBuses == 0 || totalBuses > maxEnumeratedBuses)
        return;

    auto total = std::int64_t {1};

    for (auto i = 0; i < totalBuses; ++i)
        total *= numCandidates;

    for (auto combo = std::int64_t {0}; combo < total; ++combo)
    {
        auto layout = base;
        auto remaining = combo;

        auto assign = [&](Bus& bus)
        {
            bus.numChannels =
                candidateChannels[static_cast<int>(remaining % numCandidates)];
            remaining /= numCandidates;

            // An aux bus with channels is an enabled one, as JUCE's mono and
            // stereo sets are; off, it is off.
            if (!bus.isMain)
                bus.activeByDefault = bus.numChannels > 0;
        };

        for (auto& bus: layout.inputs)
            assign(bus);

        for (auto& bus: layout.outputs)
            assign(bus);

        if (numOutputs > 0 && layout.outputs[0].numChannels == 0)
            continue;

        if (numInputs > 0 && layout.inputs[0].numChannels == 0 && !isInstrument)
            continue;

        layouts.add(layout);
    }
}

// pluginval's "Bus layout processing" (BusTests.cpp, BusLayoutProcessingTest),
// in its order: the plugin released (ScopedPluginDeinitialiser), the starting
// layout and every enumerated one tried at the first rate and block size: the
// plugin released, the layout asked (setBusesLayout), and when taken the plugin
// prepared in it and, with any channel on, 4 blocks of noise processed. The
// counts are logged; then the plugin is released, the starting layout set back
// and the plugin prepared again. It expects nothing: a plugin passes by
// surviving every layout it takes, as under pluginval.
//
// As in "Basic bus", the plugin is prepared at the first spec before the
// release, for pluginval's prepared start, and a layout is applied by the
// prepare that follows its question. Unlike pluginval, the buffers are the
// plugin's own buses rather than one shared in place, and the noise is the
// test's seeded sequence.
void busLayoutProcessing(TestContext& test)
{
    auto& plugin = test.plugin();
    const auto sampleRate = firstRate(test);
    const auto blockSize = firstBlockSize(test);

    test.prepareToProcess(plugin, sampleRate, blockSize);
    plugin.release();

    const auto originalLayout = plugin.getBusLayout();
    auto layouts = Vector<BusLayout>();
    layouts.add(originalLayout);
    enumerateLayouts(originalLayout, test.description().isInstrument(), layouts);

    test.log("Total candidate layouts to test: " + std::to_string(layouts.size()));

    auto numTested = 0;
    auto numAccepted = 0;

    for (const auto& layout: layouts)
    {
        if (test.expired())
            return;

        ++numTested;
        test.logVerbose("Trying layout: " + describeLayout(layout));

        plugin.release();

        if (!plugin.acceptsLayout(layout))
        {
            test.logVerbose("  setBusesLayout() rejected the layout");
            continue;
        }

        ++numAccepted;

        auto context = test.prepareToProcess(plugin, sampleRate, blockSize, layout);
        const auto applied = plugin.getBusLayout();

        if (!applied.acceptsExactly(layout))
            test.logVerbose("  prepare() kept the layout "
                            + describeLayout(applied));

        const auto numChannelsRequired =
            std::max(totalChannels(applied.inputs), totalChannels(applied.outputs));

        if (numChannelsRequired <= 0)
            continue;

        test.onAudioThread(
            [&]
            {
                for (auto block = 0; block < blocksPerLayout; ++block)
                {
                    context.clearMidi();
                    test.fillNoise(context);
                    plugin.process(context);
                }
            });
    }

    test.log("Layouts tested: " + std::to_string(numTested)
             + ", accepted by setBusesLayout: " + std::to_string(numAccepted));

    plugin.release();
    test.prepareToProcess(plugin, sampleRate, blockSize, originalLayout);

    test.expect(true, "the plugin survives processing in every layout it takes");
}
} // namespace BusTestsDetail

Catalogue busTests()
{
    auto tests = Catalogue();

    tests.add({.name = "Basic bus",
               .level = 4,
               .description =
                   "Lists the layouts each audio bus takes (named and discrete, "
                   "from the channel counts it takes), enables every bus, "
                   "disables the non-main ones (each a warning when refused) and "
                   "restores the starting layout, which must succeed.",
               .run = BusTestsDetail::basicBus});

    tests.add({.name = "Bus layout processing",
               .level = 4,
               .thread = TestThread::background,
               .description =
                   "For every combination of off, mono and stereo on each audio "
                   "bus (up to 6 buses; never the main output off, nor an "
                   "effect's main input), asks the plugin to take it and, when it "
                   "does, prepares it in that layout and processes 4 blocks of "
                   "noise; expects nothing but survival.",
               .run = BusTestsDetail::busLayoutProcessing});

    return tests;
}

} // namespace MakeASound::Validator
