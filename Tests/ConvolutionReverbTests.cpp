// Tests for the ConvolutionReverb plugin: its embedded responses, its layouts and
// mix, what its state restores, and its editor without a window.

#include "TestFiles.h"

#include "../Plugins/ConvolutionReverb/BuiltInIRs.h"
#include "../Plugins/ConvolutionReverb/ConvolutionReverbPanel.h"

#include <MakeASound/Files/MakeASoundFiles.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Utils/Files.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace ConvolutionReverbTests
{
using namespace nano;

namespace Files = MakeASound::Files;

using ConvolutionReverb::findBuiltInIR;
using ConvolutionReverb::getBuiltInIRs;
using ConvolutionReverb::IRSelection;
using eacp::FilePath;
using MakeASound::Buffer;
using MakeASound::BusLayout;
using MakeASoundExamples::ConvolutionReverbPanel;
using MakeASoundExamples::ConvolutionReverbPlugin;

namespace
{
constexpr auto rate = 48000.0;
constexpr auto blockSize = 256;

BusLayout makeLayout(int numInputs, int numOutputs)
{
    auto layout = BusLayout::stereoInOut(numInputs);
    layout.outputs[0].numChannels = numOutputs;
    return layout;
}

void prepare(ConvolutionReverbPlugin& plugin,
             const BusLayout& layout = BusLayout::stereoInOut(),
             double sampleRate = rate)
{
    plugin.prepare({sampleRate, blockSize, layout});
}

Buffer makeSignal(int numChannels, int numSamples)
{
    auto signal = Buffer {numChannels, numSamples};

    for (auto channel = 0; channel < numChannels; ++channel)
        for (auto n = 0; n < std::min(numSamples, blockSize); ++n)
            signal[channel][n] = std::sin(0.1f * static_cast<float>(n + channel));

    return signal;
}

// In place, as hosts often do: the input is the output's first channels.
Buffer play(ConvolutionReverbPlugin& plugin, const Buffer& input, int numOutputs)
{
    auto numInputs = input.getNumChannels();
    auto output = Buffer {numOutputs, input.getNumSamples()};
    output.copyFrom(input);

    auto context = MakeASound::ProcessContext {};
    context.prepare(makeLayout(numInputs, numOutputs));

    for (auto start = 0; start < output.getNumSamples(); start += blockSize)
    {
        auto length = std::min(blockSize, output.getNumSamples() - start);
        auto* channels = output.getChannelPointers();
        context.inputs[0].referTo(channels, numInputs, length, start);
        context.outputs[0].referTo(channels, numOutputs, length, start);
        plugin.process(context);
    }

    return output;
}

float getPeak(const Buffer& audio, int start = 0)
{
    auto peak = 0.f;

    for (auto channel: audio)
        for (auto n = start; n < audio.getNumSamples(); ++n)
            peak = std::max(peak, std::abs(channel[n]));

    return peak;
}

float getLargestDifference(const Buffer& first, const Buffer& second)
{
    auto largest = 0.f;

    for (auto channel = 0; channel < first.getNumChannels(); ++channel)
        for (auto n = 0; n < first.getNumSamples(); ++n)
            largest =
                std::max(largest, std::abs(first[channel][n] - second[channel][n]));

    return largest;
}

bool playsDryOnly(ConvolutionReverbPlugin& plugin)
{
    auto input = makeSignal(2, 4 * blockSize);
    return getLargestDifference(play(plugin, input, 2), input) == 0.f;
}

bool waitForBuild(const ConvolutionReverbPlugin& plugin)
{
    using Clock = std::chrono::steady_clock;
    auto deadline = Clock::now() + std::chrono::seconds {30};

    while (plugin.getPlayer().isBuilding())
    {
        if (Clock::now() > deadline)
            return false;

        std::this_thread::sleep_for(std::chrono::milliseconds {1});
    }

    return true;
}

void writeMonoWav(const FilePath& path, const Buffer& audio, double sampleRate)
{
    auto sink = Files::MemorySink {};
    auto writer = Files::WavWriter {};
    auto options = Files::WavWriterOptions {};
    options.sampleRate = sampleRate;
    options.numChannels = 1;
    options.bitDepth = Files::BitDepth::float32;
    check(writer.open(sink, options));
    check(writer.write(audio.getChannelPointers(), audio.getNumSamples()));
    check(writer.finish());

    auto bytes = std::string {sink.getData().begin(), sink.getData().end()};
    eacp::Files::writeFile(path, bytes);
}

FilePath writeResponse(const FilePath& folder)
{
    auto path = folder / "My Room.wav";
    auto audio = Buffer {1, 1000};
    audio[0][0] = 1.f;
    audio[0][999] = 0.5f;
    writeMonoWav(path, audio, 44100.0);
    return path;
}

std::int64_t getNumLoadedSamples(const ConvolutionReverbPlugin& plugin)
{
    auto info = plugin.getPlayer().getInfo();
    return info ? info->numSamples : 0;
}

auto tEmbedded = test("ConvolutionReverb/embedsTenDistinctResponses") = []
{
    auto monoIds = std::set<std::string_view> {"speaker-cabinet", "small-room"};
    auto ids = std::set<std::string_view> {};
    auto lengths = std::set<int> {};
    auto previousLength = 0;

    for (const auto& response: getBuiltInIRs())
    {
        auto audio = Files::loadAudioFile(response.getFlac());
        check(audio.has_value());

        if (!audio)
            continue;

        auto length = audio->audio.getNumSamples();
        check(audio->sampleRate == rate);
        check(length == std::lround(response.seconds * rate));
        check(length > previousLength);
        check(audio->audio.getNumChannels()
              == (monoIds.contains(response.id) ? 1 : 2));
        check(getPeak(audio->audio) > 0.01f);

        previousLength = length;
        lengths.insert(length);
        ids.insert(response.id);
    }

    check(ids.size() == 10 && lengths.size() == 10);
    check(findBuiltInIR("cathedral") == 9);
    check(findBuiltInIR("no such room") == -1);
};

auto tLayouts = test("ConvolutionReverb/playsATailInEveryLayout") = []
{
    for (auto layout: {makeLayout(1, 1), makeLayout(1, 2), makeLayout(2, 2)})
    {
        auto plugin = ConvolutionReverbPlugin {};
        check(plugin.acceptsLayout(layout));
        plugin.selectBuiltIn("small-room");
        prepare(plugin, layout);

        check(plugin.latencySamples() == 0);
        check(plugin.tailSamples() == 19200);

        auto input =
            makeSignal(layout.getMainInputChannels(), 19200 + 4 * blockSize);
        auto output = play(plugin, input, layout.getMainOutputChannels());

        for (auto channel = 0; channel < output.getNumChannels(); ++channel)
            check(getPeak(output.getSingleChannel(channel), 2 * blockSize)
                  > 1.0e-4f);

        check(getPeak(output, 19200 + blockSize) < 1.0e-5f);
    }

    auto plugin = ConvolutionReverbPlugin {};
    check(!plugin.acceptsLayout(makeLayout(2, 1)));
    check(!plugin.acceptsLayout(makeLayout(4, 4)));
};

auto tMix = test("ConvolutionReverb/mixesFromExactlyDryToWetOnly") = []
{
    auto plugin = ConvolutionReverbPlugin {};
    plugin.selectBuiltIn("small-room");
    plugin.params.mix.setValue(0.f);
    prepare(plugin);
    check(playsDryOnly(plugin));

    prepare(plugin, makeLayout(1, 2));
    auto mono = makeSignal(1, 4 * blockSize);
    auto both = play(plugin, mono, 2);
    check(getLargestDifference(mono, both) == 0.f);
    check(std::ranges::equal(both[0], both[1]));

    plugin.params.mix.setValue(1.f);
    prepare(plugin);
    auto input = makeSignal(2, 4 * blockSize);
    auto expected = Buffer {2, input.getNumSamples()};
    auto player = MakeASound::Convolution::IRPlayer {};
    check(player.load(getBuiltInIRs()[findBuiltInIR("small-room")].getFlac()));
    player.prepare(rate, blockSize, 2, 2);
    player.process(input, expected);
    check(getLargestDifference(play(plugin, input, 2), expected) < 1.0e-6f);
};

void checkRampedThenSettledMix(int numInputs)
{
    auto plugin = ConvolutionReverbPlugin {};
    plugin.selectBuiltIn("small-room");
    plugin.params.mix.setValue(0.2f);
    prepare(plugin, makeLayout(numInputs, 2));

    auto player = MakeASound::Convolution::IRPlayer {};
    check(player.load(getBuiltInIRs()[findBuiltInIR("small-room")].getFlac()));
    player.prepare(rate, blockSize, numInputs, 2);

    auto mix = MakeASound::Smoother {};
    auto gain = MakeASound::Smoother {};

    for (auto* smoother: {&mix, &gain})
    {
        smoother->setSampleRate(rate);
        smoother->setRampTime(0.02f);
    }

    mix.reset(plugin.params.mix.get());
    gain.reset(plugin.params.outputGain.gain());
    plugin.params.mix.setValue(0.8f);
    plugin.params.outputGain.setValue(-6.f);
    mix.setTarget(plugin.params.mix.get());
    gain.setTarget(plugin.params.outputGain.gain());

    auto input = makeSignal(numInputs, 6 * blockSize);
    auto expected = Buffer {2, input.getNumSamples()};
    player.process(input, expected);

    for (auto n = 0; n < input.getNumSamples(); ++n)
    {
        auto wetLevel = mix.next();
        auto level = gain.next();

        for (auto channel = 0; channel < 2; ++channel)
        {
            auto dry = input[std::min(channel, numInputs - 1)][n];
            auto& sample = expected[channel][n];
            sample = (dry * (1.f - wetLevel) + sample * wetLevel) * level;
        }
    }

    check(!mix.isSmoothing());
    check(!gain.isSmoothing());
    check(getLargestDifference(play(plugin, input, 2), expected) < 1.0e-6f);
}

auto tRampedMix = test("ConvolutionReverb/rampsMixAndOutputThenHoldsThem") = []
{
    checkRampedThenSettledMix(1);
    checkRampedThenSettledMix(2);
};

auto tBypass = test("ConvolutionReverb/bypassPassesTheInputAndKeepsTheTail") = []
{
    auto plugin = ConvolutionReverbPlugin {};
    plugin.selectBuiltIn("small-room");
    plugin.params.outputGain.setValue(6.f);
    plugin.params.bypass.setOn(true);
    prepare(plugin);
    check(playsDryOnly(plugin));

    plugin.params.bypass.setOn(false);
    check(getPeak(play(plugin, Buffer {2, 8 * blockSize}, 2), 4 * blockSize)
          > 1.0e-4f);
};

auto tState = test("ConvolutionReverb/stateRestoresTheSelection") = []
{
    auto folder = TestFiles::freshFolder("ConvolutionReverb", "State");
    auto path = writeResponse(folder);
    auto source = ConvolutionReverbPlugin {};
    check(source.getSelection().builtIn == "concert-hall");
    check(getNumLoadedSamples(source) == 168000);

    source.params.mix.setValue(0.8f);
    source.selectBuiltIn("bright-plate");
    auto builtIn = source.saveState(MakeASound::StateContext::Session);

    check(source.selectFile(path));
    check(source.getSelection().isFile());
    check(source.isStateSnapshotCurrent());
    auto file = source.saveState(MakeASound::StateContext::Preset);

    auto restored = ConvolutionReverbPlugin {};
    prepare(restored);
    restored.loadState(builtIn, MakeASound::StateContext::Session);
    check(restored.getSelection() == IRSelection {"bright-plate", ""});
    check(getNumLoadedSamples(restored) == 86400);
    check(restored.params.mix.get() == 0.8f);

    restored.loadState(file, MakeASound::StateContext::Preset);
    check(restored.getSelection() == IRSelection {"", path.str()});
    check(restored.getSelectionName() == "My Room.wav");
    check(getNumLoadedSamples(restored) == 1000);
    check(waitForBuild(restored));

    restored.loadState(file, MakeASound::StateContext::Preset);
    check(!restored.getPlayer().isBuilding());

    restored.loadState("{}", MakeASound::StateContext::Session);
    check(restored.getSelection() == IRSelection {"", path.str()});
};

auto tMissing = test("ConvolutionReverb/aMissingFilePlaysDryAndKeepsItsPath") = []
{
    auto folder = TestFiles::freshFolder("ConvolutionReverb", "Missing");
    auto path = writeResponse(folder);
    auto source = ConvolutionReverbPlugin {};
    check(source.selectFile(path));
    auto document = source.saveState(MakeASound::StateContext::Session);
    eacp::Files::removeAll(path);

    auto plugin = ConvolutionReverbPlugin {};
    plugin.loadState(document, MakeASound::StateContext::Session);
    prepare(plugin);

    check(plugin.getSelection() == IRSelection {"", path.str()});
    check(plugin.saveState(MakeASound::StateContext::Session) == document);
    check(plugin.getLoadError().find("My Room.wav") != std::string::npos);
    check(plugin.tailSamples() == 0);
    check(playsDryOnly(plugin));

    auto panel = ConvolutionReverbPanel {plugin};
    check(panel.getStatusText() == plugin.getLoadError());
    check(panel.getResponses().getText() == "My Room.wav");

    writeResponse(folder);
    plugin.loadState(document, MakeASound::StateContext::Session);
    check(plugin.getLoadError().empty());
    check(getNumLoadedSamples(plugin) == 1000);
};

auto tFromDry = test("ConvolutionReverb/staysAudibleFromDryToANewResponse") = []
{
    constexpr auto length = 20 * 48000;
    auto folder = TestFiles::freshFolder("ConvolutionReverb", "FromDry");
    auto path = folder / "Slow To Build.wav";
    auto impulse = Buffer {1, length};
    impulse[0][0] = 1.f;
    writeMonoWav(path, impulse, rate);

    auto plugin = ConvolutionReverbPlugin {};
    plugin.params.mix.setValue(1.f);
    plugin.selectBuiltIn("no such room");
    prepare(plugin);
    check(playsDryOnly(plugin));

    auto input = Buffer {2, blockSize};
    input.fill(1.f);
    auto quietest = 1.f;

    auto playBlock = [&]
    {
        auto output = play(plugin, input, 2);

        for (auto channel: output)
            quietest = std::min(quietest, *std::ranges::min_element(channel));
    };

    check(plugin.selectFile(path));

    using Clock = std::chrono::steady_clock;
    auto deadline = Clock::now() + std::chrono::seconds {30};

    while (plugin.getPlayer().isBuilding() && Clock::now() < deadline)
        playBlock();

    check(plugin.tailSamples() == length);

    for (auto block = 0; block < 20; ++block)
        playBlock();

    plugin.selectBuiltIn("no such room");
    check(plugin.tailSamples() == 0);

    for (auto block = 0; block < 20; ++block)
        playBlock();

    check(quietest > 0.99f);
    check(playsDryOnly(plugin));
};

auto tBadFile = test("ConvolutionReverb/aBadFileKeepsTheResponse") = []
{
    auto folder = TestFiles::freshFolder("ConvolutionReverb", "BadFile");
    auto path = folder / "Notes.wav";
    eacp::Files::writeFile(path, "not audio");

    auto plugin = ConvolutionReverbPlugin {};
    plugin.selectBuiltIn("chamber");
    check(!plugin.selectFile(path));
    check(plugin.getSelection() == IRSelection {"chamber", ""});
    check(getNumLoadedSamples(plugin) == 115200);
    check(plugin.getLoadError().find("Notes.wav") != std::string::npos);

    plugin.selectBuiltIn("chamber");
    check(plugin.getLoadError().empty());
};

auto tRates = test("ConvolutionReverb/followsTheSampleRate") = []
{
    auto plugin = ConvolutionReverbPlugin {};
    plugin.selectBuiltIn("small-room");

    for (auto sampleRate: {48000.0, 96000.0, 44100.0})
    {
        prepare(plugin, BusLayout::stereoInOut(), sampleRate);
        check(!plugin.getPlayer().isBuilding());
        check(plugin.tailSamples() == std::lround(0.4 * sampleRate));
        check(getPeak(play(plugin, makeSignal(2, 4 * blockSize), 2), 2 * blockSize)
              > 1.0e-4f);
    }
};

// The tail a host reads when it is told of a change.
struct TailListener : MakeASound::HostEditListener
{
    using Tails = std::vector<int>;

    explicit TailListener(ConvolutionReverbPlugin& pluginToUse)
        : plugin(pluginToUse)
    {
        plugin.setHostEditListener(this);
    }

    ~TailListener() { plugin.setHostEditListener(nullptr); }

    void beginParameterEdit(int) noexcept override {}
    void performParameterEdit(int, float) noexcept override {}
    void endParameterEdit(int) noexcept override {}
    void tailChanged() noexcept override { tails.push_back(plugin.tailSamples()); }

    Tails takeTails()
    {
        check(waitForBuild(plugin));
        check(eacp::Threads::flushMessageThread());
        return std::exchange(tails, {});
    }

    ConvolutionReverbPlugin& plugin;
    Tails tails;
};

auto tAnnounces = test("ConvolutionReverb/tellsTheHostOfANewTail") = []
{
    using Tails = TailListener::Tails;

    auto plugin = ConvolutionReverbPlugin {};
    auto host = TailListener {plugin};
    plugin.selectBuiltIn("small-room");
    check(host.takeTails().empty());

    prepare(plugin);
    check(host.takeTails() == Tails {19200});

    plugin.selectBuiltIn("chamber");
    check(host.takeTails() == Tails {115200});

    plugin.selectBuiltIn("chamber");
    check(host.takeTails().empty());

    prepare(plugin, BusLayout::stereoInOut(), 96000.0);
    check(plugin.tailSamples() == 230400);
    check(host.takeTails().empty());

    prepare(plugin, makeLayout(1, 2), rate);
    plugin.selectBuiltIn("no such room");
    check(host.takeTails() == Tails {0});

    plugin.selectBuiltIn("small-room");
    check(host.takeTails() == Tails {19200});

    auto folder = TestFiles::freshFolder("ConvolutionReverb", "Announces");
    check(plugin.selectFile(writeResponse(folder)));
    auto fileTails = host.takeTails();
    check(plugin.tailSamples() > 0 && plugin.tailSamples() != 19200);
    check(fileTails == Tails {plugin.tailSamples()});
};

auto tPanel = test("ConvolutionReverb/panelShowsAndStepsTheSelection") = []
{
    auto plugin = ConvolutionReverbPlugin {};
    auto panel = ConvolutionReverbPanel {plugin};
    check(panel.getResponses().getNumItems() == 10);
    check(panel.getResponses().getText() == "Concert Hall (3.50 s)");
    check(panel.getStatusText() == "Concert Hall, stereo, 3.50 s, 48 kHz");

    panel.stepResponse(1);
    check(plugin.getSelection().builtIn == "cathedral");
    panel.stepResponse(1);
    check(plugin.getSelection().builtIn == "speaker-cabinet");
    check(panel.getStatusText() == "Speaker Cabinet, mono, 0.05 s, 48 kHz");

    auto folder = TestFiles::freshFolder("ConvolutionReverb", "Panel");
    auto files = MakeASound::Vector<std::string> {writeResponse(folder).str()};
    check(panel.isInterestedInFileDrop(files));
    check(!panel.isInterestedInFileDrop({"/notes.txt"}));
    panel.filesDropped(files, {});
    check(panel.getResponses().getNumItems() == 11);
    check(panel.getResponses().getText() == "My Room.wav");
    check(panel.getStatusText() == "My Room.wav, mono, 0.02 s, 44.1 kHz");

    panel.stepResponse(-1);
    check(plugin.getSelection().builtIn == "cathedral");
    check(panel.getResponses().getNumItems() == 10);

    plugin.selectBuiltIn("chamber");
    panel.refresh();
    check(panel.getResponses().getText() == "Chamber (2.40 s)");
};

auto tEditor = test("ConvolutionReverb/editorClosesDuringALoad") = []
{
    auto plugin = ConvolutionReverbPlugin {};
    prepare(plugin, BusLayout::stereoInOut(), 44100.0);

    auto editor = plugin.createEditor();
    auto size = editor->initialSize();
    auto& view = editor->view();
    view.setBounds(
        {0.f, 0.f, static_cast<float>(size.width), static_cast<float>(size.height)});
    view.resized();
    editor->onAttached();
    view.renderToImage(1.f);

    plugin.selectBuiltIn("cathedral");
    editor->onRemoved();
    editor.reset();

    check(waitForBuild(plugin));
    check(plugin.getSelection().builtIn == "cathedral");
    plugin.selectBuiltIn("concert-hall");
};
} // namespace
} // namespace ConvolutionReverbTests
