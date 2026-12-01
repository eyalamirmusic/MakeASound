#include "ProcessingTests.h"
#include "Locale.h"
#include "Signal.h"
#include "TestContext.h"

#include <algorithm>
#include <clocale>
#include <cmath>
#include <string>

namespace MakeASound::Validator
{

namespace
{
// Named, so a unity batch holding CoreTests.cpp keeps the two files' helpers
// apart.
namespace Processing
{
std::string describeRate(double sampleRate)
{
    return std::to_string(static_cast<int>(std::lround(sampleRate)));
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

// What a spec's blocks put out that no host should be handed.
struct BadSamples
{
    void count(const ProcessContext& context) noexcept
    {
        for (const auto& output: context.outputs)
        {
            nans += countNaNs(output);
            infs += countInfs(output);
            subnormals += countSubnormals(output);
        }
    }

    int nans = 0;
    int infs = 0;
    int subnormals = 0;
};

// pluginval's AudioProcessingTest::runAudioProcessingTest (BasicTests.cpp), the
// body of both "Audio processing" (releaseBeforePrepare true) and
// "Non-releasing audio processing" (false): prepared once at the first rate and
// block size, then for every rate with every block size a prepare, after a
// release() or not, a note drawn from the test's sequence (a channel, then a
// number, drawn for every plugin), and 10 blocks of noise; for an instrument
// the note on at sample min(10, block size) of the first block and its note off
// at 0 of the last, velocity 0.5. No NaN, infinite or subnormal sample may come
// out.
//
// Without the release, a prepare() still stops a prepared plugin first, as
// JUCE's prepareToPlay does when it is called twice (a VST3 deactivated, an
// Audio Unit uninitialised). What JUCE adds, and this does too, is its VST3
// host skipping a prepare at the rate and the block size the active plugin
// already has, so the first spec runs on from the first prepare without a
// reset; after a release the plugin is inactive and nothing is skipped. Its
// Audio Unit host never skips one, and a CLAP plugin, which JUCE does not host,
// is deactivated and activated again as the CLAP host must. Unlike pluginval,
// the noise is the test's seeded sequence, and the buffers are the plugin's own
// buses rather than one shared in place.
void runAudioProcessing(TestContext& test, bool releaseBeforePrepare)
{
    auto& plugin = test.plugin();
    const auto& rates = test.options().sampleRates;
    const auto& sizes = test.options().blockSizes;

    if (rates.empty() || sizes.empty())
        test.skip("no sample rate or block size to test");

    const auto skipsSameSpec =
        !releaseBeforePrepare && test.description().format == PluginFormat::VST3;
    const auto instrument = test.description().isInstrument();
    constexpr auto numBlocks = 10;

    auto context = test.prepareToProcess(plugin, rates[0], sizes[0]);
    auto preparedRate = rates[0];
    auto preparedSize = sizes[0];

    for (auto sampleRate: rates)
    {
        for (auto blockSize: sizes)
        {
            if (test.expired())
                return;

            const auto spec = describeRate(sampleRate) + " Hz, "
                              + std::to_string(blockSize) + " samples";
            test.log("Testing with sample rate " + describeRate(sampleRate)
                     + " and block size " + std::to_string(blockSize));

            if (releaseBeforePrepare)
                plugin.release();

            if (!skipsSameSpec || sampleRate != preparedRate
                || blockSize != preparedSize)
            {
                context = test.prepareToProcess(plugin, sampleRate, blockSize);
                preparedRate = sampleRate;
                preparedSize = blockSize;
            }

            // pluginval's 1 to 16, as a 0-based channel.
            const auto noteChannel = test.random().nextInt(16);
            const auto noteNumber = test.random().nextInt(128);

            // min(10, block size) is past a block of 10 or fewer samples; the
            // last sample of the block instead.
            const auto noteOnOffset = std::min(10, std::max(0, blockSize - 1));
            auto bad = BadSamples();

            test.onAudioThread(
                [&]
                {
                    for (auto block = 0; block < numBlocks; ++block)
                    {
                        context.clearMidi();

                        if (instrument && !context.midiIn.empty())
                        {
                            auto& midi = context.midiIn[0];

                            if (block == 0)
                                midi.add(MIDI::Event::noteOn(
                                    noteChannel, noteNumber, 0.5f, noteOnOffset));

                            if (block == numBlocks - 1)
                                midi.add(MIDI::Event::noteOff(
                                    noteChannel, noteNumber, 0.5f, 0));
                        }

                        test.fillNoise(context);
                        plugin.process(context);
                        bad.count(context);
                    }
                });

            test.expect(bad.nans == 0,
                        std::to_string(bad.nans) + " NaN samples out at " + spec);
            test.expect(bad.infs == 0,
                        std::to_string(bad.infs) + " infinite samples out at "
                            + spec);
            test.expect(bad.subnormals == 0,
                        std::to_string(bad.subnormals) + " subnormal samples out at "
                            + spec);
        }
    }
}

void audioProcessing(TestContext& test)
{
    runAudioProcessing(test, true);
}

void nonReleasingAudioProcessing(TestContext& test)
{
    runAudioProcessing(test, false);
}

// pluginval's (LocaleTest.cpp): the C locale, as setlocale(LC_ALL, nullptr)
// names it, must not change. pluginval asks on the instance every test shares,
// already loaded and, from strictness 3, prepared and processed by the tests
// before it, then, when the plugin has an editor, releases it (its
// ScopedPluginDeinitialiser), opens and closes the editor ("Opening
// editor...") and prepares it again; here the test's own instance is loaded,
// prepared and processed for a few blocks, then the editor half follows the
// same way through the run's EditorSupport (TestContext::hasEditor). pluginval
// needs a GUI for the whole test and leaves it out with --skip-gui-tests; this
// one still runs then, without the editor half, since the rest opens nothing.
//
// Where this differs from pluginval: pluginval compares against the locale read
// at static init, which is right for it, since it runs one plugin per process.
// Here a process may load several (per-plugin and in-process runs, discovery in
// process), so the locale just before this test's own load is compared: a
// change another plugin made, or this one made in an earlier load, must not
// fail this one. runJob and in-process discovery set the locale back after each
// job and scan (ScopedLocaleRestore), so that one is normally the startup
// locale; when it is not, that is logged and passes. A plugin that changes the
// locale only once per process (at module load, say) is therefore caught only
// where this test's load is the first, as in a per-test worker. A changed
// locale is set back afterwards, so the rest of this process (another plugin's
// tests, the worker's own number formatting) does not run under it.
void localeStability(TestContext& test)
{
    const auto& startup = startupLocale();
    test.log("INFO: Startup Locale: [" + startup + "]");

    const auto beforeLoad = currentLocale();

    if (beforeLoad != startup)
        test.log("INFO: The locale had already changed before this test loaded "
                 "the plugin, to ["
                 + beforeLoad
                 + "]: by an earlier load in this process or the host; only a "
                   "change from that one fails");

    auto& plugin = test.plugin();
    auto context =
        test.prepareToProcess(plugin, firstRate(test), firstBlockSize(test));
    constexpr auto numBlocks = 4;

    test.onAudioThread(
        [&]
        {
            for (auto block = 0; block < numBlocks; ++block)
            {
                context.clearMidi();
                test.fillNoise(context);
                plugin.process(context);
            }
        });

    if (test.options().skipGuiTests)
        test.logVerbose("GUI tests are skipped: the editor is not opened");
    else if (test.hasEditor())
    {
        plugin.release();

        {
            test.log("Opening editor...");
            const auto shown = test.showEditor();
        }

        test.prepareToProcess(plugin, firstRate(test), firstBlockSize(test));
    }

    const auto newLocale = currentLocale();
    test.expect(newLocale == beforeLoad,
                "Plugin changed locale. This can cause unexpected behavior. ["
                    + beforeLoad + "] became [" + newLocale + "]");
    test.log("INFO: Shutdown Locale: [" + newLocale + "]");

    if (newLocale != beforeLoad)
    {
        const auto* restored = std::setlocale(LC_ALL, beforeLoad.c_str());
        test.log(restored != nullptr
                     ? "INFO: The locale was set back to [" + beforeLoad + "]"
                     : "INFO: The locale could not be set back to [" + beforeLoad
                           + "]");
    }
}

// pluginval's (ExtremeTests.cpp, LargerThanPreparedBlockSizeTest): it processes
// blocks twice the prepared size only for a format that is neither an Audio
// Unit nor a VST, so LV2 and LADSPA, and logs that it skips the rest, passing.
// No format the hosting library loads allows a larger block either: a VST3's
// setupProcessing maxSamplesPerBlock, an Audio Unit's MaximumFramesPerSlice and
// a CLAP plugin's activate max_frames_count each bound every block (an AUv3's
// maximumFramesToRender and AAX's maximum the same), and the hosted adapters
// size their own buffers to the prepared block. So every plugin here takes
// pluginval's skip, a CLAP one too; the larger block for a format where it is
// legal is in plan.md's "New tests beyond pluginval".
void largerThanPreparedBlockSize(TestContext& test)
{
    test.log("INFO: Skipping test for plugin format");
    test.logVerbose(std::string(Miro::enumToString(test.description().format))
                    + " bounds every block by the block size it was prepared "
                      "with");
}
} // namespace Processing
} // namespace

Test audioProcessingTest()
{
    return {.name = "Audio processing",
            .level = 3,
            .thread = TestThread::background,
            .description =
                "Prepares at every sample rate with every block size, releasing "
                "the plugin before each prepare, and processes 10 blocks of "
                "seeded noise (a random note on and off for an instrument); no "
                "NaN, infinite or subnormal sample may come out.",
            .run = Processing::audioProcessing};
}

Test nonReleasingAudioProcessingTest()
{
    return {.name = "Non-releasing audio processing",
            .level = 6,
            .thread = TestThread::background,
            .description =
                "\"Audio processing\" with no release between prepares: "
                "prepares at every sample rate with every block size, a VST3 "
                "not again at the spec it has, and processes 10 blocks of "
                "seeded noise (a random note on and off for an instrument); no "
                "NaN, infinite or subnormal sample may come out.",
            .run = Processing::nonReleasingAudioProcessing};
}

Test localeTest()
{
    return {.name = "Ensuring that the locale does not change during execution",
            .level = 1,
            .description =
                "Loads the plugin, prepares it, processes a few blocks and, "
                "unless GUI tests are skipped, opens and closes its editor; the C "
                "locale must still be the one it was before the load (pluginval: "
                "the one the process started with, in its one plugin per "
                "process).",
            .run = Processing::localeStability};
}

Test largerThanPreparedBlockSizeTest()
{
    return {.name = "Process called with a larger than prepared block size",
            .level = 8,
            .description =
                "pluginval processes blocks twice the prepared size for LV2 and "
                "LADSPA only and skips every other format; every format here "
                "(VST3, AU, CLAP) bounds its blocks by the prepared size, so it "
                "is skipped, logged and passed.",
            .run = Processing::largerThanPreparedBlockSize};
}

} // namespace MakeASound::Validator
