#pragma once

#include "Editors.h"
#include "Events.h"
#include "Random.h"
#include "Test.h"
#include "../Hosting/FormatManager.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace MakeASound::Validator
{

// What a running test sees: its plugin, its own random sequence, the run's
// options, and where its expectations and log go. Made by the Runner for one
// job and used on the message thread (see TestThread), with eacp's event loop
// available: loading a plugin needs one. Plugins load with `hostToUse`, whose
// editors are `editorsToUse.editors` whenever those are set.
class TestContext
{
public:
    TestContext(const Hosting::FormatManager& formatsToUse,
                Hosting::HostInfo hostToUse,
                const Hosting::PluginDescription& descriptionToUse,
                const Options& optionsToUse,
                const Test& testToUse,
                std::uint64_t testSeed,
                EventSink sinkToUse,
                EditorSupport editorsToUse = {});

    ~TestContext();

    TestContext(const TestContext&) = delete;
    TestContext& operator=(const TestContext&) = delete;

    // The job's instance, freshly loaded for this test the first time it is
    // asked (a test that never asks never loads one, which is what lets the
    // open tests time a load of their own). A load that fails ends the test as
    // an error.
    Hosting::HostedPlugin& plugin();

    // Destroys the job's instance; the next plugin() loads another.
    void unloadPlugin();

    // Another instance, owned by the caller: a load that fails is a null plugin
    // and the error.
    Hosting::LoadResult loadInstance();

    const Hosting::PluginDescription& description() const noexcept
    {
        return described;
    }

    const Options& options() const noexcept { return runOptions; }
    int strictness() const noexcept { return runOptions.strictness; }

    // The test's own sequence, the same on every run with the same seed.
    Random& random() noexcept { return sequence; }

    // Records a passed or a failed expectation; a failed one logs `message`.
    void expect(bool condition, std::string_view message);

    template <typename T>
    void expectEquals(const T& actual, const T& expected, std::string_view message)
    {
        expect(actual == expected, message);
    }

    void log(std::string_view message);

    // log(), only with Options::verbose.
    void logVerbose(std::string_view message);

    // Ends the test as skipped, with why. Does not return.
    [[noreturn]] void skip(std::string_view reason);

    // Past the test's timeout: Options::timeoutMs since it started or last made
    // progress (resetTimeout, an expectation or a log line), as pluginval's
    // timeout. A test's loops stop when it is, failing the test.
    bool expired() const noexcept;

    // Restarts the timeout, and tells a worker's parent the test is alive.
    void resetTimeout();

    // Runs `blocks`, a test's process calls: on a thread of their own for a
    // `background` test, pumping the event loop until they return (a plugin may
    // need its main thread meanwhile), and right here for a `message` one.
    void onAudioThread(const std::function<void()>& blocks);

    // Pumps the event loop until `ready()` or `timeoutMs`, the event-driven wait
    // a fixed sleep would otherwise be. True when ready.
    bool waitFor(const std::function<bool()>& ready, int timeoutMs);

    // A context over `plugin`'s own buses, every one supplied, and the plugin
    // prepared for it. Message thread.
    ProcessContext
        prepareToProcess(Plugin& plugin, double sampleRate, int blockSize);

    // The same with the plugin prepared for `layout` (one its acceptsLayout()
    // takes), and the context over the layout the plugin is in afterwards,
    // which is the current one where prepare() could not apply `layout`.
    ProcessContext prepareToProcess(Plugin& plugin,
                                    double sampleRate,
                                    int blockSize,
                                    const BusLayout& layout);

    // Every input bus of `context` filled with this test's noise.
    void fillNoise(ProcessContext& context) noexcept;

    // A normalised value for `parameter` from this test's sequence. Below
    // strictness 8 a two-state parameter gets only 0 or 1, since many plugins
    // misbehave between their two states.
    float randomNormalised(const Parameter& parameter) noexcept;

    // Every automatable parameter of `plugin` to a randomNormalised() value.
    // Message thread.
    void randomiseParameters(Plugin& plugin);

    // Whether the plugin takes notes: an instrument, or one with a MIDI input.
    bool takesNotes() const noexcept;

    // For the editor tests: whether this run can show editors
    // (EditorSupport::available) and the plugin has one, as JUCE's hosts answer
    // for a hosted plugin: an Audio Unit always (a unit with no view of its own
    // gets AUGenericView), a VST3 that made a view when scanned, a CLAP plugin
    // that offers clap.gui. Without editor support it logs why, once per test,
    // and answers false, so a run that cannot show editors treats every plugin
    // as one without. With editor support, loads the plugin. Message thread.
    bool hasEditor();

    // The plugin's editor made and shown in a window of its own, then the event
    // loop pumped for 200 ms for it to settle; destroying the result closes it.
    // Null when hasEditor() is false or the plugin made no editor. Message
    // thread.
    OwningPointer<EditorWindow> showEditor();

    // Pumps the event loop for `milliseconds`, as a fixed sleep that keeps the
    // message thread serving the plugin and its editor would.
    void pumpFor(int milliseconds);

    int passes() const noexcept { return passCount; }
    int failures() const noexcept { return failureCount; }

private:
    void emit(EventKind kind, std::string_view text);

    const Hosting::FormatManager& formats;
    Hosting::HostInfo host;
    Hosting::PluginDescription described;
    const Options& runOptions;
    const Test& test;
    Random sequence;
    EventSink sink;
    EditorSupport editorSupport;
    OwningPointer<Hosting::HostedPlugin> instance;
    std::chrono::steady_clock::time_point deadline;
    std::chrono::steady_clock::time_point lastReported;
    int passCount = 0;
    int failureCount = 0;
    bool toldNoEditorSupport = false;
};

// Thrown by TestContext::skip and by a plugin() that cannot load; the Runner
// turns it into the job's status.
struct TestStopped
{
    Status status = Status::error;
    std::string reason;
};

} // namespace MakeASound::Validator
