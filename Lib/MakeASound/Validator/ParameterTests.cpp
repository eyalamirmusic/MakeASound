#include "ParameterTests.h"
#include "Signal.h"
#include "TestContext.h"

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/Mutex.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace MakeASound::Validator
{

// Named, since a unity build puts this file in one TU with CoreTests.cpp, whose
// anonymous helpers share some of these names.
namespace ParameterTestsDetail
{
std::string describeSpec(double sampleRate, int blockSize)
{
    return std::to_string(static_cast<int>(std::lround(sampleRate))) + " Hz, "
           + std::to_string(blockSize) + " samples";
}

// pluginval's getNonBypassAutomatableParameters, as CoreTests.cpp has it: the
// indices of the automatable parameters but the bypass, in the plugin's order.
Vector<int> nonBypassAutomatable(const Plugin& plugin)
{
    auto indices = Vector<int>();
    const auto& list = plugin.parameters();

    for (auto i = 0; i < list.size(); ++i)
        if (list[i].isAutomatable() && !list[i].isBypass())
            indices.add(i);

    return indices;
}

// pluginval's getRandomParameterValue over a sequence of the test's own,
// TestContext::randomNormalised's rule: below strictness 8 a two-state parameter
// gets only 0 or 1. Hosted parameters count their steps as VST3 does, so two
// states are one step (JUCE's getNumSteps() == 2).
float randomValue(Random& random,
                  const Parameter& parameter,
                  int strictness) noexcept
{
    const auto twoState = parameter.isBoolean() || parameter.numSteps() == 1;

    if (twoState && strictness < 8)
        return random.nextBool() ? 1.f : 0.f;

    return random.nextFloat();
}

// A normalised value set as JUCE's hosted setValue sets it: linear over the
// plain range, never snapped (CoreTests.cpp's setUnsnapped).
void setUnsnapped(Parameter& parameter, float normalised) noexcept
{
    const auto low = parameter.minValue();
    const auto high = parameter.maxValue();
    parameter.setValue(low + std::clamp(normalised, 0.f, 1.f) * (high - low));
}

// pluginval's `auto r = ut.getRandom()`: a copy of the generator from where the
// test starts. Its noise is an unseeded juce::Random apart from r; ours is
// seeded (one of the bugs plan.md fixes) by a generator of its own, made from
// the test's sequence after r was copied, so r's draws keep pluginval's order.
struct Sequences
{
    explicit Sequences(TestContext& test)
        : r(test.random())
        , noise(test.random().next())
    {
    }

    Random r;
    Random noise;
};

// pluginval's Automation (BasicTests.cpp, AutomationTest), in its order: the
// plugin released and prepared at the first rate and block size, then for
// every rate with every block size, released and prepared again, a note
// channel and number drawn (always; a note on and off only for an instrument),
// and the block processed in sub-blocks of 32 samples, each after up to 10
// random values (min(10, parameters): an index, then a value) for the
// automatable parameters but the bypass. The whole block's output is then
// checked: no NaN, no infinity, and above strictness 5 no subnormal (below, a
// warning).
//
// Fixed, as plan.md says: pluginval's subnormal check above 5 calls countInfs,
// so it never fails on subnormals; this one counts them.
//
// The releases are pluginval's (release(), JUCE's releaseResources()), the
// first a no-op on this test's fresh instance. Divergences the hosting library
// forces: pluginval's setValue from its test thread reaches a hosted VST3 at
// offset 0 of the next block, which is setParameterFromAudioThread here (an
// Audio Unit's is an immediate scheduled event, a CLAP's a param event at 0),
// called on the thread that processes, as pluginval's. pluginval's buffer is
// in place; here the inputs take the noise and the outputs are checked.
void automation(TestContext& test)
{
    const auto& rates = test.options().sampleRates;
    const auto& sizes = test.options().blockSizes;

    if (rates.empty() || sizes.empty())
        test.skip("no sample rate or block size to test with");

    auto& plugin = test.plugin();
    const auto strictness = test.strictness();
    const auto subnormalsAreErrors = strictness > 5;
    const auto isInstrument = test.description().isInstrument();
    const auto& list = plugin.parameters();
    const auto indices = nonBypassAutomatable(plugin);
    constexpr auto subBlockSize = 32;
    constexpr auto noteOffset = std::min(10, subBlockSize);

    plugin.release();
    test.prepareToProcess(plugin, rates[0], sizes[0]);

    auto sequences = Sequences(test);
    auto& r = sequences.r;

    for (auto sampleRate: rates)
    {
        for (auto blockSize: sizes)
        {
            if (test.expired())
                return;

            const auto spec = describeSpec(sampleRate, blockSize);
            test.log("Testing with sample rate "
                     + std::to_string(static_cast<int>(std::lround(sampleRate)))
                     + " and block size " + std::to_string(blockSize)
                     + " and sub-block size " + std::to_string(subBlockSize));

            plugin.release();
            auto whole = test.prepareToProcess(plugin, sampleRate, blockSize);

            // Refers to a sub-range of `whole` per sub-block; owns no audio.
            auto block = ProcessContext();
            block.prepare(plugin.getBusLayout());

            // JUCE's r.nextInt ({ 1, 17 }) is one draw, as this is.
            const auto noteChannel = r.nextInt(16);
            const auto noteNumber = r.nextInt(128);
            const auto sendsNotes = isInstrument && !block.midiIn.empty();

            test.onAudioThread(
                [&]
                {
                    auto done = 0;

                    for (auto blockNum = 0;; ++blockNum)
                    {
                        block.clearMidi();

                        if (sendsNotes && blockNum == 0)
                            block.midiIn[0].add(MIDI::Event::noteOn(
                                noteChannel, noteNumber, 0.5f, noteOffset));

                        const auto changes = std::min(10, indices.size());

                        for (auto i = 0; i < changes; ++i)
                        {
                            const auto index = indices[r.nextInt(indices.size())];
                            plugin.setParameterFromAudioThread(
                                index, randomValue(r, list[index], strictness));
                        }

                        const auto numThisTime =
                            std::min(subBlockSize, blockSize - done);

                        if (sendsNotes && blockSize - done <= subBlockSize)
                            block.midiIn[0].add(MIDI::Event::noteOff(
                                noteChannel, noteNumber, 0.5f, noteOffset));

                        for (auto i = 0; i < block.inputs.size(); ++i)
                        {
                            block.inputs[i] =
                                whole.inputs[i].getSubBuffer(done, numThisTime);
                            fillNoise(block.inputs[i], sequences.noise);
                        }

                        for (auto i = 0; i < block.outputs.size(); ++i)
                            block.outputs[i] =
                                whole.outputs[i].getSubBuffer(done, numThisTime);

                        plugin.process(block);
                        done += numThisTime;

                        if (done >= blockSize)
                            break;
                    }
                });

            auto nans = 0;
            auto infs = 0;
            auto subnormals = 0;

            for (const auto& output: whole.outputs)
            {
                nans += countNaNs(output);
                infs += countInfs(output);
                subnormals += countSubnormals(output);
            }

            test.expect(nans == 0,
                        std::to_string(nans)
                            + " NaN samples out under automation at " + spec);
            test.expect(infs == 0,
                        std::to_string(infs)
                            + " infinite samples out under automation at " + spec);

            if (subnormalsAreErrors)
                test.expect(subnormals == 0,
                            std::to_string(subnormals)
                                + " subnormal samples out under automation at "
                                + spec);
            else if (subnormals > 0)
                test.log("!!! WARNING: " + std::to_string(subnormals)
                         + " subnormal samples out under automation at " + spec);
        }
    }
}

// pluginval's testParameterInfo, verbose: what JUCE's AudioProcessorParameter
// says of a parameter, as far as a MakeASound parameter says it (it has no
// category, orientation or meta flag), with every value's text for a discrete
// one, as getAllValueStrings() reads them (each step's text from the plugin).
void logParameterInfo(TestContext& test, int index, const Parameter& parameter)
{
    const auto steps = parameter.numSteps();
    auto valueStrings = std::string();

    if (steps > 0)
    {
        for (auto step = 0; step <= steps && !test.expired(); ++step)
        {
            const auto normalised =
                static_cast<float>(step) / static_cast<float>(steps);
            valueStrings += (step == 0 ? "" : "|")
                            + parameter.valueToText(parameter.toPlain(normalised));
        }
    }

    test.logVerbose(
        "Parameter info: index - " + std::to_string(index) + ", paramName - "
        + parameter.name() + ", defaultValue - "
        + std::to_string(parameter.toNormalized(parameter.defaultValue()))
        + ", label - " + parameter.label() + ", numSteps - " + std::to_string(steps)
        + ", isDiscrete - " + std::to_string(steps > 0 ? 1 : 0) + ", isBoolean - "
        + std::to_string(parameter.isBoolean() || steps == 1 ? 1 : 0)
        + ", isAutomatable - " + std::to_string(parameter.isAutomatable() ? 1 : 0)
        + ", all value strings - " + valueStrings);
}

// pluginval's "Parameters" (AllParametersTest), the same body as its
// "Automatable Parameters": for each automatable parameter but the bypass, its
// info logged and its accessors called (the value, its text, the value for
// that text, the current value's text). It expects nothing: a plugin passes by
// surviving, as under pluginval.
void parameters(TestContext& test)
{
    auto& plugin = test.plugin();
    const auto& list = plugin.parameters();
    const auto indices = nonBypassAutomatable(plugin);

    for (auto index: indices)
    {
        if (test.expired())
            return;

        const auto& parameter = list[index];
        test.logVerbose("Testing parameter: " + std::to_string(index) + " - "
                        + parameter.name());

        logParameterInfo(test, index, parameter);

        test.logVerbose("Testing accessors");

        // getValue(), getText (value), getValueForText (text) and
        // getCurrentValueAsText(), read and dropped as pluginval drops them.
        const auto value = parameter.getNormalized();
        const auto text = parameter.valueToText(parameter.toPlain(value));
        const auto valueForText = parameter.textToValue(text);
        const auto currentValueAsText = parameter.valueToText(parameter.getValue());
        static_cast<void>(valueForText);
        static_cast<void>(currentValueAsText);
    }

    test.expect(true, "the plugin survives reading every parameter's info");
    test.logVerbose(std::to_string(indices.size()) + " parameters read");
}

// What pluginval's two WaitableEvents carry between the message thread's loop
// and the audio thread.
struct Handshake
{
    void signal(bool& flag)
    {
        {
            auto lock = eacp::Threads::ScopedLock(mutex);
            flag = true;
        }

        changed.notifyAll();
    }

    void wait(const bool& flag)
    {
        auto lock = eacp::Threads::ScopedLock(mutex);
        changed.wait(lock, [&] { return flag; });
    }

    eacp::Threads::Mutex mutex;
    eacp::Threads::ConditionVariable changed;
    bool started = false;
    bool ended = false;
};

// pluginval's "Parameter thread safety" (ParameterThreadSafetyTest), in its
// order: r copied, and a copy of r handed to a call on the message thread that,
// as the plugin's own UI would, sets every automatable parameter but the bypass
// to a random value 500 times (setValueNotifyingHost: a host-side setValue on
// the message thread here, which a hosted VST3 sends to its controller and its
// processor); the plugin released and prepared at 44100 Hz for 32 samples; a
// note channel and number drawn from r; once that call has started, 500 blocks
// of 32, each after every parameter takes a value from r on the audio thread
// (setParameterFromAudioThread), a note on in the first and off in the last
// for an instrument; then a wait for the message thread's loop to end. It
// expects nothing: a plugin passes by surviving, as under pluginval.
//
// One difference of order: pluginval posts the call before it prepares, and
// prepares a VST3 on the message thread, so for a VST3 the whole loop runs
// before the prepare and nothing actually overlaps (an AU and a CLAP it
// prepares on its own thread, concurrently). Here the body is on the message
// thread, so the prepare comes first and the loop always runs while the audio
// thread processes, which is what the test means to exercise. The release
// before the prepare is pluginval's (a no-op on this test's fresh instance).
void parameterThreadSafety(TestContext& test)
{
    auto& plugin = test.plugin();
    const auto strictness = test.strictness();
    const auto isInstrument = test.description().isInstrument();
    const auto& list = plugin.parameters();
    const auto indices = nonBypassAutomatable(plugin);
    constexpr auto numBlocks = 500;
    constexpr auto blockSize = 32;
    constexpr auto noteOffset = std::min(10, blockSize);

    auto sequences = Sequences(test);
    auto& r = sequences.r;
    auto threadRandom = r;

    plugin.release();
    auto context = test.prepareToProcess(plugin, 44100.0, blockSize);

    const auto noteChannel = r.nextInt(16);
    const auto noteNumber = r.nextInt(128);
    const auto sendsNotes = isInstrument && !context.midiIn.empty();

    // Shared, so the call outlives nothing it needs: the audio thread waits for
    // its end before onAudioThread returns.
    auto handshake = std::make_shared<Handshake>();

    eacp::Threads::callAsync(
        [&, handshake, threadRandom]() mutable
        {
            handshake->signal(handshake->started);

            for (auto i = 0; i < numBlocks && !test.expired(); ++i)
                for (auto index: indices)
                    setUnsnapped(list[index],
                                 randomValue(threadRandom, list[index], strictness));

            handshake->signal(handshake->ended);
        });

    test.onAudioThread(
        [&]
        {
            handshake->wait(handshake->started);

            for (auto i = 0; i < numBlocks && !test.expired(); ++i)
            {
                context.clearMidi();

                if (sendsNotes && i == 0)
                    context.midiIn[0].add(MIDI::Event::noteOn(
                        noteChannel, noteNumber, 0.5f, noteOffset));

                if (sendsNotes && i == numBlocks - 1)
                    context.midiIn[0].add(
                        MIDI::Event::noteOff(noteChannel, noteNumber, 0.5f, 0));

                for (auto index: indices)
                    plugin.setParameterFromAudioThread(
                        index, randomValue(r, list[index], strictness));

                for (auto& input: context.inputs)
                    fillNoise(input, sequences.noise);

                plugin.process(context);
            }

            handshake->wait(handshake->ended);
        });

    test.expect(true,
                "the plugin survives values from the message and the audio thread "
                "at once");
}
} // namespace ParameterTestsDetail

Catalogue parameterTests()
{
    auto tests = Catalogue();

    tests.add({.name = "Automation",
               .level = 3,
               .thread = TestThread::background,
               .description =
                   "At every sample rate with every block size, processes in "
                   "32-sample sub-blocks, setting up to 10 random parameter values "
                   "from the audio thread before each (a note on and off for an "
                   "instrument); no NaN or infinite sample may come out.",
               .levelNotes = {{.fromLevel = 1,
                               .text = "Subnormal samples are logged as warnings "
                                       "below strictness 6."},
                              {.fromLevel = 6,
                               .text = "From 6 they fail it (pluginval means "
                                       "to, but its check counts infinities)."}},
               .run = ParameterTestsDetail::automation});

    tests.add({.name = "Parameters",
               .level = 7,
               .description = "For each automatable parameter but the bypass: "
                              "logs its info (verbose) and reads its value, its "
                              "text and the value for that text; expects nothing "
                              "but survival.",
               .run = ParameterTestsDetail::parameters});

    tests.add({.name = "Parameter thread safety",
               .level = 7,
               .thread = TestThread::background,
               .description =
                   "The message thread sets every automatable parameter but the "
                   "bypass to random values 500 times while the audio thread sets "
                   "its own and processes 500 blocks of 32 samples; expects nothing "
                   "but survival.",
               .run = ParameterTestsDetail::parameterThreadSafety});

    return tests;
}

} // namespace MakeASound::Validator
