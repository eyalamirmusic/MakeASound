#include "EditorTests.h"
#include "DpiAwareness.h"
#include "TestContext.h"
#include "TimedRounds.h"
#include "../Plugin/Realtime/MessageThread.h"

#include <eacp/Core/Threads/Thread.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>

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

// The automatable parameters but the bypass, as CoreTests.cpp has it.
Vector<int> nonBypassAutomatable(const Plugin& plugin)
{
    auto indices = Vector<int>();
    const auto& list = plugin.parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (list[i].isAutomatable() && !list[i].isBypass())
            indices.add(i);

    return indices;
}

// A random value for a parameter, as ParameterTests.cpp's randomValue: below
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

// Runs `work` on a thread of its own, as pluginval runs a background-thread
// test's body, while the message thread pumps the event loop in 10 ms slices
// with the plugin's editor told what its processor reported between them, as a
// host's UI timer would; rethrows what the thread threw. No timeout of its own,
// as TestContext::onAudioThread: `work` stops at the test's, and a plugin that
// never returns is the worker's parent's to stop.
void onTestThread(Hosting::HostedPlugin& plugin, const std::function<void()>& work)
{
    auto done = std::atomic<bool>(false);
    auto failure = std::exception_ptr();
    auto wait = MessageThreadWait();

    auto thread = eacp::Threads::Thread(
        [&]
        {
            try
            {
                work();
            }
            catch (...)
            {
                failure = std::current_exception();
            }

            done = true;
            wait.wake();
        },
        eacp::Threads::ThreadOptions {.name = "Stressor Test"});

    while (!done.load())
    {
        plugin.syncEditorWithProcessor();
        wait.until([&] { return done.load(); }, 10);
    }

    thread.join();

    if (failure != nullptr)
        std::rethrow_exception(failure);
}

// From onTestThread's thread: `call` on the message thread, which is pumping,
// waited for, as pluginval's callOnMessageThreadAndWait; rethrows what it threw.
void callOnMessageThreadAndWait(const std::function<void()>& call)
{
    auto finished = std::make_shared<std::promise<void>>();
    auto result = finished->get_future();

    callOnMessageThread(
        [finished, &call]
        {
            try
            {
                call();
                finished->set_value();
            }
            catch (...)
            {
                finished->set_exception(std::current_exception());
            }
        });

    result.get();
}

// From onTestThread's thread: a sleep until `milliseconds` have passed on
// steady_clock, in slices of at most 10 ms, which stops early past the test's
// timeout. Elapsed time rather than a count of slices, since each 10 ms sleep
// on the macOS CI runners takes 35 to 40 ms.
void sleepOnTestThread(const TestContext& test, int milliseconds)
{
    sleepFor(std::chrono::milliseconds(milliseconds),
             [&] { return test.expired(); });
}

// When the plugin has an editor, it is opened twice, cold then warm, each
// expected to be made and each time logged (verbose).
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

// When the plugin has an editor, it is released and prepared at the first rate
// and block size, a thread processes blocks of noise without a pause, and once
// its first block is done the editor is opened on the message thread and
// expected; the thread stops before the editor closes, and is joined after.
// Every format is prepared on the message thread.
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
        eacp::Threads::ThreadOptions {.name = "Stressor Audio"});

    // No timeout of its own, as TestContext::onAudioThread: a process() that
    // never returns is the worker's parent's to stop.
    while (!wait.until([&] { return started.load(); }, 1000))
    {
    }

    if (failure == nullptr)
    {
        const auto shown = test.showEditor();
        test.expect(shown != nullptr, "Unable to create editor");

        // The thread stops before the editor closes.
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

// Editor Automation's rounds: pluginval's 100 (1000 above strictness 5) rounds
// of 10 ms sleeps, as the wall-clock time they were meant to take, 1 s (10 s),
// since a 10 ms sleep on the macOS CI runners takes 35 to 40 ms and a round's
// own parameter sets 10 to 15 ms more, which stretched 1000 rounds to 50 s
// there. At least a tenth of pluginval's rounds run, 10 (100), however slow
// each one is, so a plugin whose sets are slow is still moved enough times to
// matter, and the overrun stays a tenth of what the plain count would cost.
TimedRounds editorAutomationRounds(int strictness) noexcept
{
    const auto strict = strictness > 5;

    return {.budget = std::chrono::milliseconds(strict ? 10000 : 1000),
            .pause = std::chrono::milliseconds(10),
            .minRounds = strict ? 100 : 10};
}

// Opens the editor on the message thread whether or not the plugin has one (a
// plugin without simply has none open; the test still runs then, since its
// parameter sets from a background thread are worth making without an editor)
// and then, from a background thread as pluginval does, for 1 s (10 s above
// strictness 5; editorAutomationRounds), sets every parameter, the bypass and
// those not automatable included, to a random value and sleeps 10 ms between
// rounds. Meanwhile the message thread pumps the event loop, in which the editor
// draws and is told what the processor reported. What a set from that thread
// does is the format's (HostedPlugin.h): an Audio Unit is set right there, as
// JUCE's host sets it; a VST3's processor takes the value in its next block and
// its controller is told on the message thread, as JUCE's host does; a CLAP
// plugin hears it through the main thread's next block or flush, since the CLAP
// spec allows no call from that thread, so the CLAP path cannot be pluginval's.
// It expects nothing: a plugin passes by surviving.
void editorAutomation(TestContext& test)
{
    const auto shown = test.showEditor();
    auto& plugin = test.plugin();
    auto& r = test.random();
    const auto strictness = test.strictness();
    const auto& list = plugin.parameters();
    const auto rounds = editorAutomationRounds(strictness);
    auto count = 0;

    onTestThread(plugin,
                 [&]
                 {
                     count = runTimedRounds(
                         rounds,
                         [&] { return test.expired(); },
                         [&]
                         {
                             for (auto i = 0; i < list.size(); ++i)
                                 setUnsnapped(list[i],
                                              randomValue(r, list[i], strictness));

                             test.resetTimeout();
                         });
                 });

    // Past the timeout the test ends here, logging nothing, since a log line is
    // progress and would restart the timeout the Runner fails it for.
    if (test.expired())
        return;

    test.logVerbose("Rounds of parameter changes: " + std::to_string(count));

    test.expect(true,
                "the plugin survives random values for every parameter with its "
                "editor open");
}

// When the plugin has an editor, the plugin is released and the editor opened,
// then opened again after JUCE's setRateAndBufferSizeDetails (0, 0), and the
// plugin is prepared again as it was. The test's instance is prepared at the
// first rate and block size first, so the release has something to release.
// JUCE's setRateAndBufferSizeDetails only stores the two numbers in the host's
// AudioProcessor and tells the plugin nothing, so the second opening is the
// first again here. It expects nothing of either: a plugin passes by surviving.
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

// Built on Windows alone (DpiAwareness.h): when the plugin has an editor, it is
// opened and closed with the thread's DPI awareness disabled, as in a host that
// is not per-monitor aware. It expects nothing: a plugin passes by surviving.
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

// Opens the editor on the message thread whether or not the plugin has one,
// then, from a background thread as pluginval does, saves the state, sets every
// automatable parameter but the bypass to a random value, restores the state,
// and sleeps 2 s for the plugin's asynchronous reaction, while the message
// thread pumps the event loop, in which that reaction runs and the editor is
// told what the processor reported. The values are set from the background
// thread in every format (see editorAutomation for what each does with them).
// The state is saved and restored there for an Audio Unit, as JUCE's host does;
// on the message thread, waited for, for a VST3, as pluginval has it (JUCE
// routes a VST3's state there), and for a CLAP plugin, whose state the spec
// keeps on the main thread. It expects nothing: a plugin passes by surviving.
void backgroundThreadState(TestContext& test)
{
    auto& r = test.random();
    const auto shown = test.showEditor();
    auto& plugin = test.plugin();
    const auto strictness = test.strictness();
    const auto& list = plugin.parameters();
    const auto indices = nonBypassAutomatable(plugin);
    const auto stateOnMessageThread = test.description().format != PluginFormat::AU;

    test.logVerbose(stateOnMessageThread
                        ? "State saved and restored on the message thread, values "
                          "set from a background thread"
                        : "State saved and restored and values set from a "
                          "background thread");

    auto onStateThread = [&](const std::function<void()>& call)
    {
        if (stateOnMessageThread)
            callOnMessageThreadAndWait(call);
        else
            call();
    };

    onTestThread(plugin,
                 [&]
                 {
                     auto original = HostState();
                     onStateThread([&] { original = saveHostState(plugin); });

                     for (auto index: indices)
                         setUnsnapped(list[index],
                                      randomValue(r, list[index], strictness));

                     onStateThread([&] { loadHostState(plugin, original); });
                     sleepOnTestThread(test, 2000);
                 });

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
                           "parameter to a random value from a background thread, "
                           "10 ms apart, for 1 s (at least 10 times).",
            .levelNotes = {{.fromLevel = 6,
                            .text = "For 10 s (at least 100 times), not 1 s."}},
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
                "With the editor open (when there is one), from a background "
                "thread: saves the state, sets every automatable parameter but "
                "the bypass to a random value, restores the state and gives the "
                "plugin 2 s to react (a VST3's or CLAP plugin's state is saved "
                "and restored on the message thread).",
            .run = EditorTestsDetail::backgroundThreadState};
}

} // namespace MakeASound::Validator
