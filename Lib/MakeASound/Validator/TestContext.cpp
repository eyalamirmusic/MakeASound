#include "TestContext.h"
#include "Signal.h"
#include "../Plugin/Realtime/MessageThread.h"

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <exception>
#include <utility>

namespace MakeASound::Validator
{

TestContext::TestContext(const Hosting::FormatManager& formatsToUse,
                         Hosting::HostInfo hostToUse,
                         const Hosting::PluginDescription& descriptionToUse,
                         const Options& optionsToUse,
                         const Test& testToUse,
                         std::uint64_t testSeed,
                         EventSink sinkToUse,
                         EditorSupport editorsToUse)
    : formats(formatsToUse)
    , host(std::move(hostToUse))
    , described(descriptionToUse)
    , runOptions(optionsToUse)
    , test(testToUse)
    , sequence(testSeed)
    , sink(std::move(sinkToUse))
    , editorSupport(std::move(editorsToUse))
    , deadline(std::chrono::steady_clock::now()
               + std::chrono::milliseconds(optionsToUse.timeoutMs))
    , lastReported(std::chrono::steady_clock::now())
{
    if (editorSupport.editors)
        host.editors = editorSupport.editors;
}

TestContext::~TestContext() = default;

Hosting::HostedPlugin& TestContext::plugin()
{
    if (instance == nullptr)
    {
        auto loaded = loadInstance();

        if (loaded.plugin == nullptr)
            throw TestStopped {Status::error,
                               "could not load " + described.name + ": "
                                   + loaded.error};

        instance = std::move(loaded.plugin);
    }

    return *instance;
}

void TestContext::unloadPlugin()
{
    instance = nullptr;
}

Hosting::LoadResult TestContext::loadInstance()
{
    auto result = formats.load(described, host);

    if (result.plugin == nullptr && result.error.empty())
        result.error = "the format loaded nothing";

    return result;
}

void TestContext::expect(bool condition, std::string_view message)
{
    if (condition)
    {
        ++passCount;
        resetTimeout();
        return;
    }

    ++failureCount;
    emit(EventKind::failure, "FAILED: " + std::string(message));
}

void TestContext::log(std::string_view message)
{
    emit(EventKind::log, message);
}

void TestContext::logVerbose(std::string_view message)
{
    if (runOptions.verbose)
        log(message);
    else
        resetTimeout();
}

void TestContext::skip(std::string_view reason)
{
    throw TestStopped {Status::skipped, std::string(reason)};
}

bool TestContext::expired() const noexcept
{
    return std::chrono::steady_clock::now() >= deadline;
}

void TestContext::resetTimeout()
{
    constexpr auto reportEvery = std::chrono::seconds(1);
    const auto now = std::chrono::steady_clock::now();

    if (now - lastReported >= reportEvery)
        emit(EventKind::progress, {});
    else
        deadline = now + std::chrono::milliseconds(runOptions.timeoutMs);
}

void TestContext::onAudioThread(const std::function<void()>& blocks)
{
    if (test.thread == TestThread::message)
    {
        blocks();
        return;
    }

    auto done = std::atomic<bool>(false);
    auto failure = std::exception_ptr();
    auto wait = MessageThreadWait();

    auto audio = eacp::Threads::Thread(
        [&]
        {
            try
            {
                blocks();
            }
            catch (...)
            {
                failure = std::current_exception();
            }

            done = true;
            wait.wake();
        },
        eacp::Threads::ThreadOptions {.name = "Stressor Audio"});

    // No timeout of its own: a plugin that never returns from process() cannot
    // be stopped from inside its process, which is what a worker's parent is for.
    while (!wait.until([&] { return done.load(); }, 1000))
    {
    }

    audio.join();

    if (failure != nullptr)
        std::rethrow_exception(failure);
}

bool TestContext::waitFor(const std::function<bool()>& ready, int timeoutMs)
{
    return eacp::Threads::runEventLoopUntil(ready, eacp::Time::MS {timeoutMs});
}

ProcessContext
    TestContext::prepareToProcess(Plugin& target, double sampleRate, int blockSize)
{
    return prepareToProcess(target, sampleRate, blockSize, target.getBusLayout());
}

ProcessContext TestContext::prepareToProcess(Plugin& target,
                                             double sampleRate,
                                             int blockSize,
                                             const BusLayout& layout)
{
    target.prepare(
        {.sampleRate = sampleRate, .maxBlockSize = blockSize, .layout = layout});

    auto context = ProcessContext();
    const auto applied = target.getBusLayout();
    context.prepare(applied);

    for (auto i = 0; i < applied.inputs.size(); ++i)
        context.inputs[i].setSize(applied.inputs[i].numChannels, blockSize);

    for (auto i = 0; i < applied.outputs.size(); ++i)
        context.outputs[i].setSize(applied.outputs[i].numChannels, blockSize);

    return context;
}

void TestContext::fillNoise(ProcessContext& context) noexcept
{
    for (auto& input: context.inputs)
        Validator::fillNoise(input, sequence);
}

float TestContext::randomNormalised(const Parameter& parameter) noexcept
{
    auto twoState = parameter.isBoolean() || parameter.numSteps() == 1;

    if (twoState && strictness() < 8)
        return sequence.nextBool() ? 1.f : 0.f;

    return sequence.nextFloat();
}

void TestContext::randomiseParameters(Plugin& target)
{
    const auto& list = target.parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (list[i].isAutomatable())
            list[i].setNormalized(randomNormalised(list[i]));
}

bool TestContext::takesNotes() const noexcept
{
    return described.hasMidiInput || described.isInstrument();
}

bool TestContext::hasEditor()
{
    if (!editorSupport.available())
    {
        if (!toldNoEditorSupport)
            log("INFO: No editor is opened: " + editorSupport.whyUnavailable());

        toldNoEditorSupport = true;
        return false;
    }

    auto& loaded = plugin();

    if (!loaded.hasEditor())
        return false;

    return described.format == PluginFormat::AU || described.hasEditor;
}

OwningPointer<EditorWindow> TestContext::showEditor()
{
    if (!hasEditor())
        return {};

    auto editor = plugin().createEditor();

    if (editor == nullptr)
        return {};

    auto window = editorSupport.windows(std::move(editor), described.name);

    // 200 ms of pumping for the window to initialise itself, on every platform.
    if (window != nullptr)
        pumpFor(200);

    return window;
}

void TestContext::pumpFor(int milliseconds)
{
    eacp::Threads::runEventLoopFor(eacp::Time::MS {milliseconds});
}

void TestContext::emit(EventKind kind, std::string_view text)
{
    lastReported = std::chrono::steady_clock::now();
    deadline = lastReported + std::chrono::milliseconds(runOptions.timeoutMs);

    if (!sink)
        return;

    auto event = Event();
    event.kind = kind;
    event.test = test.name;
    event.text = std::string(text);
    sink(event);
}

} // namespace MakeASound::Validator
