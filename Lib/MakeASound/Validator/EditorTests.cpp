#include "EditorTests.h"
#include "DpiAwareness.h"
#include "TestContext.h"
#include "../Plugin/Realtime/MessageThread.h"

#include <eacp/Core/Threads/Thread.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <string>

namespace MakeASound::Validator
{

// Named, since a unity build puts this file in one TU with CoreTests.cpp and
// ParameterTests.cpp, whose helpers share some of these names.
namespace EditorTestsDetail
{
using Clock = std::chrono::steady_clock;

std::string millisecondsSince(Clock::time_point start)
{
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    return std::to_string(elapsed.count()) + " ms";
}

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

// pluginval's getNonBypassAutomatableParameters, as CoreTests.cpp has it.
Vector<int> nonBypassAutomatable(const Plugin& plugin)
{
    auto indices = Vector<int>();
    const auto& list = plugin.parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (list[i].isAutomatable() && !list[i].isBypass())
            indices.add(i);

    return indices;
}

// pluginval's getRandomParameterValue (ParameterTests.cpp's randomValue): below
// strictness 8 a two-state parameter gets only 0 or 1.
float randomValue(Random& random, const Parameter& parameter, int strictness) noexcept
{
    const auto twoState = parameter.isBoolean() || parameter.numSteps() == 1;

    if (twoState && strictness < 8)
        return random.nextBool() ? 1.f : 0.f;

    return random.nextFloat();
}

// JUCE's hosted setValue: linear over the plain range, never snapped
// (CoreTests.cpp's setUnsnapped).
void setUnsnapped(Parameter& parameter, float normalised) noexcept
{
    const auto low = parameter.minValue();
    const auto high = parameter.maxValue();
    parameter.setValue(low + std::clamp(normalised, 0.f, 1.f) * (high - low));
}

// JUCE's getStateInformation and setStateInformation for a hosted plugin, as
// CoreTests.cpp's HostState: the component's chunk and, for a VST3, the
// controller's.
struct HostState
{
    std::string component;
    std::string controller;
};

HostState saveHostState(Hosting::HostedPlugin& plugin)
{
    return {.component = plugin.saveState(StateContext::Session),
            .controller = plugin.saveControllerState()};
}

void loadHostState(Hosting::HostedPlugin& plugin, const HostState& state)
{
    plugin.loadState(state.component, StateContext::Session);
    plugin.loadControllerState(state.controller);
}

// Pumps the event loop for `milliseconds` in 10 ms slices, between which the
// plugin's editor is told what its processor reported, as a host's UI timer
// would; stops early past the test's timeout.
void pumpWithEditorSync(TestContext& test,
                        Hosting::HostedPlugin& plugin,
                        int milliseconds)
{
    constexpr auto slice = 10;

    for (auto waited = 0; waited < milliseconds && !test.expired(); waited += slice)
    {
        plugin.syncEditorWithProcessor();
        test.pumpFor(slice);
    }
}

// pluginval's EditorTest: when the plugin has an editor, it is opened twice,
// cold then warm, each expected to be made and each time logged (verbose).
void editor(TestContext& test)
{
    if (!test.hasEditor())
        return;

    auto start = Clock::now();

    {
        const auto shown = test.showEditor();
        test.expect(shown != nullptr, "Unable to create editor");
        test.logVerbose("Time taken to open editor (cold): "
                        + millisecondsSince(start));
    }

    start = Clock::now();

    {
        const auto shown = test.showEditor();
        test.expect(shown != nullptr, "Unable to create editor on second attempt");
        test.logVerbose("Time taken to open editor (warm): "
                        + millisecondsSince(start));
    }
}

// pluginval's EditorWhilstProcessingTest: when the plugin has an editor, it is
// released and prepared at the first rate and block size, a thread processes
// blocks of noise without a pause, and once its first block is done the editor
// is opened on the message thread and expected; the thread stops before the
// editor closes, and is joined after. pluginval prepares a VST3 on the message
// thread and other formats on its test thread, which is the message thread
// for this test anyway: here every format is prepared there.
void editorWhilstProcessing(TestContext& test)
{
    if (!test.hasEditor())
        return;

    auto& plugin = test.plugin();
    plugin.release();
    auto context =
        test.prepareToProcess(plugin, firstRate(test), firstBlockSize(test));

    auto shouldProcess = std::atomic<bool>(true);
    auto started = std::atomic<bool>(false);
    auto done = std::atomic<bool>(false);
    auto failure = std::exception_ptr();
    auto wait = MessageThreadWait();

    auto audio = eacp::Threads::Thread(
        [&]
        {
            try
            {
                while (shouldProcess)
                {
                    context.clearMidi();
                    test.fillNoise(context);
                    plugin.process(context);

                    if (!started.exchange(true))
                        wait.wake();
                }
            }
            catch (...)
            {
                failure = std::current_exception();
                started = true;
            }

            done = true;
            wait.wake();
        },
        eacp::Threads::ThreadOptions {.name = "MSValidator Audio"});

    // No timeout of its own, as TestContext::onAudioThread: a process() that
    // never returns is the worker's parent's to stop.
    while (!wait.until([&] { return started.load(); }, 1000))
    {
    }

    if (failure == nullptr)
    {
        const auto shown = test.showEditor();
        test.expect(shown != nullptr, "Unable to create editor");

        // Before the editor closes, as pluginval stops its thread.
        shouldProcess = false;
    }

    // And here when the thread failed before its first block was done.
    shouldProcess = false;

    while (!wait.until([&] { return done.load(); }, 1000))
    {
    }

    audio.join();

    if (failure != nullptr)
        std::rethrow_exception(failure);
}

// pluginval's EditorAutomationTest, which opens the editor whether or not the
// plugin has one (a plugin without simply has none open) and then, 100 times
// (1000 above strictness 5), sets every parameter, the bypass and those not
// automatable included, to a random value and sleeps 10 ms. pluginval sets
// them from a background thread; the hosting library takes a host-side value
// on the message thread only, so here they are set there and the 10 ms are a
// pump of the event loop, in which the editor draws and is told what the
// processor reported. It expects nothing: a plugin passes by surviving.
void editorAutomation(TestContext& test)
{
    const auto shown = test.showEditor();
    auto& plugin = test.plugin();
    auto& r = test.random();
    const auto strictness = test.strictness();
    const auto& list = plugin.parameters();
    auto numBlocks = strictness > 5 ? 1000 : 100;

    while (--numBlocks >= 0)
    {
        if (test.expired())
            return;

        for (auto i = 0; i < list.size(); ++i)
            setUnsnapped(list[i], randomValue(r, list[i], strictness));

        pumpWithEditorSync(test, plugin, 10);
    }

    test.expect(true,
                "the plugin survives random values for every parameter with its "
                "editor open");
}

// pluginval's EditorStressTest: when the plugin has an editor, the plugin is
// released (its ScopedPluginDeinitialiser) and the editor opened, then opened
// again after JUCE's setRateAndBufferSizeDetails (0, 0), and the plugin is
// prepared again as it was. pluginval's instance is the one every test shares,
// prepared by the tests before it; this test's own is prepared at the first
// rate and block size first, so the release has something to release. JUCE's
// setRateAndBufferSizeDetails only stores the two numbers in the host's
// AudioProcessor and tells the plugin nothing, so the second opening is the
// first again here. It expects nothing of either: a plugin passes by
// surviving.
void editorStress(TestContext& test)
{
    if (!test.hasEditor())
        return;

    auto& plugin = test.plugin();
    const auto rate = firstRate(test);
    const auto blockSize = firstBlockSize(test);

    test.prepareToProcess(plugin, rate, blockSize);
    plugin.release();

    {
        test.log("Testing opening Editor with released processing");
        const auto shown = test.showEditor();
    }

    {
        test.log("Testing opening Editor with 0 sample rate and block size");
        const auto shown = test.showEditor();
    }

    test.prepareToProcess(plugin, rate, blockSize);
    test.expect(true, "the plugin survives its editor opening while released");
}

// pluginval's EditorDPITest, which JUCE builds on Windows alone: when the
// plugin has an editor, it is opened and closed with the thread's DPI
// awareness disabled, as in a host that is not per-monitor aware. It expects
// nothing: a plugin passes by surviving.
void editorDpiAwareness(TestContext& test)
{
    if (!test.hasEditor())
        return;

    const auto disabler = ScopedDpiAwarenessDisabler();
    test.logVerbose(disabler.disabled()
                        ? "The thread's DPI awareness is disabled"
                        : "The thread was not per-monitor DPI aware: nothing to "
                          "disable");

    {
        test.log("Testing opening Editor with DPI Awareness disabled");
        const auto shown = test.showEditor();
    }

    test.expect(true, "the plugin survives its editor opening DPI unaware");
}

// pluginval's BackgroundThreadStateTest, which opens the editor whether or not
// the plugin has one, then from its test thread saves the state, sets every
// automatable parameter but the bypass to a random value and restores the
// state (a VST3's state calls on the message thread), and sleeps 2 s for the
// plugin's asynchronous reaction. The hosting library takes state and
// host-side values on the message thread only, so here all of it runs there,
// with the editor open, and the 2 s are a pump of the event loop, in which
// that reaction runs and the editor is told what the processor reported. It
// expects nothing: a plugin passes by surviving.
void backgroundThreadState(TestContext& test)
{
    auto& r = test.random();
    const auto shown = test.showEditor();
    auto& plugin = test.plugin();
    const auto strictness = test.strictness();
    const auto& list = plugin.parameters();

    const auto original = saveHostState(plugin);

    for (auto index: nonBypassAutomatable(plugin))
        setUnsnapped(list[index], randomValue(r, list[index], strictness));

    loadHostState(plugin, original);
    pumpWithEditorSync(test, plugin, 2000);

    test.expect(true,
                "the plugin survives its state saved, changed and restored with "
                "its editor open");
}
} // namespace EditorTestsDetail

Test editorTest()
{
    return {.name = "Editor",
            .level = 2,
            .needsGui = true,
            .description = "When the plugin has an editor: opens it twice, cold "
                           "then warm, and expects it made each time (a verbose "
                           "run logs how long each took).",
            .run = EditorTestsDetail::editor};
}

Test editorWhilstProcessingTest()
{
    return {.name = "Open editor whilst processing",
            .level = 4,
            .needsGui = true,
            .description =
                "When the plugin has an editor: prepares it at the first rate and "
                "block size, processes noise on another thread without a pause, "
                "and opens the editor on the message thread meanwhile; expects "
                "it made.",
            .run = EditorTestsDetail::editorWhilstProcessing};
}

Test editorAutomationTest()
{
    return {.name = "Editor Automation",
            .level = 5,
            .thread = TestThread::background,
            .needsGui = true,
            .description = "With the editor open (when there is one), sets every "
                           "parameter to a random value 100 times, 10 ms apart.",
            .levelNotes = {{.fromLevel = 6, .text = "1000 times, not 100."}},
            .run = EditorTestsDetail::editorAutomation};
}

Test editorStressTest()
{
    return {.name = "Editor stress",
            .level = 6,
            .needsGui = true,
            .description = "When the plugin has an editor: releases the plugin, "
                           "opens the editor twice and prepares the plugin "
                           "again.",
            .run = EditorTestsDetail::editorStress};
}

Test editorDpiAwarenessTest()
{
    return {.name = "Editor DPI Awareness",
            .level = 3,
            .needsGui = true,
            .description = "When the plugin has an editor: opens it with the "
                           "thread's DPI awareness disabled (Windows only).",
            .run = EditorTestsDetail::editorDpiAwareness};
}

Test backgroundThreadStateTest()
{
    return {.name = "Background thread state",
            .level = 7,
            .thread = TestThread::background,
            .needsGui = true,
            .description =
                "With the editor open (when there is one): saves the state, sets "
                "every automatable parameter but the bypass to a random value, "
                "restores the state and gives the plugin 2 s to react.",
            .run = EditorTestsDetail::backgroundThreadState};
}

} // namespace MakeASound::Validator
