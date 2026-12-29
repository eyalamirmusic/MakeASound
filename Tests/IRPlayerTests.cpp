// Tests for IRPlayer: what it plays after prepare(), what its worker hands over while
// audio runs, the crossfade between the two, and its threads getting in each other's
// way. Audio runs on the test's own thread, block by block.

#include "FilesTestHelpers.h"

#include <MakeASound/Convolution/MakeASoundConvolution.h>
#include <MakeASound/Realtime/MessageThreadPtr.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/ThreadUtils.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <thread>
#include <utility>
#include <vector>

namespace IRPlayerTests
{
using namespace nano;

namespace Files = MakeASound::Files;

using MakeASound::Buffer;
using MakeASound::ReadOnlyBuffer;
using MakeASound::Convolution::IRPlayer;
using MakeASound::Convolution::IRPlayerOptions;
using MakeASound::DSP::SincQuality;

namespace
{
constexpr auto rate = 48000.0;
constexpr auto blockSize = 64;
constexpr auto fadeLength = 1440;
constexpr auto tolerance = 1.0e-4f;

IRPlayerOptions plainOptions()
{
    auto options = IRPlayerOptions {};
    options.response.normaliseEnergy = false;
    options.response.quality = SincQuality::fast();
    return options;
}

Buffer makeNoise(int numChannels, int numSamples, unsigned seed)
{
    auto generator = std::mt19937 {seed};
    auto noise = Buffer {numChannels, numSamples};

    for (auto channel: noise)
        for (auto& sample: channel)
            sample = static_cast<float>(generator() / 2147483648.0 - 1.0);

    return noise;
}

Files::LoadedAudio makeResponse(int numChannels, int numSamples, unsigned seed)
{
    auto audio = makeNoise(numChannels, numSamples, seed);
    audio.applyGain(0.1f);
    return {std::move(audio), rate};
}

// Convolving with it is a gain.
Files::LoadedAudio makeGain(float gain, double sampleRate = rate)
{
    auto audio = Buffer {1, 1};
    audio.fill(gain);
    return {std::move(audio), sampleRate};
}

Buffer makeConstant(int numChannels, int numSamples)
{
    auto audio = Buffer {numChannels, numSamples};
    audio.fill(1.f);
    return audio;
}

Buffer makeImpulse(int numChannels, int numSamples)
{
    auto audio = Buffer {numChannels, numSamples};

    for (auto channel: audio)
        channel[0] = 1.f;

    return audio;
}

Buffer play(IRPlayer& player,
            const Buffer& input,
            int numOutputs,
            int callLength = blockSize)
{
    auto output = Buffer {numOutputs, input.getNumSamples()};
    output.fill(7.f);

    for (auto start = 0; start < input.getNumSamples(); start += callLength)
    {
        auto length = std::min(callLength, input.getNumSamples() - start);
        auto inputBlock = ReadOnlyBuffer {
            input.getChannelPointers(), input.getNumChannels(), length, start};
        auto outputBlock = output.getSubBuffer(start, length);
        player.process(inputBlock, outputBlock);
    }

    return output;
}

float playConstant(IRPlayer& player)
{
    return play(player, makeConstant(1, blockSize), 1)[0][blockSize - 1];
}

std::vector<float> convolveDirectly(const Buffer& input,
                                    int inputChannel,
                                    const Buffer& response,
                                    int responseChannel)
{
    auto signal = input[inputChannel];
    auto taps = response[responseChannel];
    auto result = std::vector<float>();

    for (auto n = 0; n < signal.size(); ++n)
    {
        auto sum = 0.0;

        for (auto k = 0; k <= std::min(n, taps.size() - 1); ++k)
            sum += static_cast<double>(taps[k]) * signal[n - k];

        result.push_back(static_cast<float>(sum));
    }

    return result;
}

template <typename First, typename Second>
bool isClose(const First& first, const Second& second, float allowed = tolerance)
{
    return std::equal(first.begin(),
                      first.end(),
                      second.begin(),
                      second.end(),
                      [allowed](float a, float b)
                      { return std::abs(a - b) <= allowed; });
}

bool isClose(const Buffer& first, const Buffer& second, float allowed = tolerance)
{
    if (first.getNumChannels() != second.getNumChannels())
        return false;

    for (auto channel = 0; channel < first.getNumChannels(); ++channel)
        if (!isClose(first[channel], second[channel], allowed))
            return false;

    return true;
}

bool isClose(float first, float second, float allowed = tolerance)
{
    return std::abs(first - second) <= allowed;
}

bool waitUntil(const std::function<bool()>& ready)
{
    using Clock = std::chrono::steady_clock;
    auto deadline = Clock::now() + std::chrono::seconds {30};

    while (!ready())
    {
        if (Clock::now() > deadline)
            return false;

        std::this_thread::sleep_for(std::chrono::milliseconds {1});
    }

    return true;
}

bool waitForBuild(IRPlayer& player)
{
    return waitUntil([&] { return !player.isBuilding(); });
}

int reapAll()
{
    auto total = 0;

    while (auto count = MakeASound::reapMessageThreadPtrsNow())
        total += count;

    return total;
}

bool movesLinearly(const Buffer& output, float from, float to)
{
    auto samples = output[0];

    for (auto n = 0; n < samples.size(); ++n)
    {
        auto progress = std::min(1.f, static_cast<float>(n + 1) / fadeLength);

        if (!isClose(samples[n], from + progress * (to - from)))
            return false;
    }

    return true;
}

auto tDirect = test("IRPlayer/playsTheResponseRightAfterPrepare") = []
{
    auto input = makeNoise(2, 2000, 1);
    auto response = makeResponse(2, 700, 2);

    for (auto callLength: {1, 17, blockSize, 1000})
    {
        auto player = IRPlayer {plainOptions()};
        check(player.load(response));
        check(!player.isBuilding());
        check(player.getTailLengthInSamples() == 0);

        player.prepare(rate, blockSize, 2, 2);
        check(!player.isBuilding());
        check(player.getTailLengthInSamples() == 700);

        auto output = play(player, input, 2, callLength);

        for (auto channel: {0, 1})
            check(
                isClose(output[channel],
                        convolveDirectly(input, channel, response.audio, channel)));
    }
};

auto tUnprepared = test("IRPlayer/isSilentUntilPreparedAndLoaded") = []
{
    auto player = IRPlayer {plainOptions()};
    auto input = makeConstant(1, 100);

    check(player.load(makeGain(1.f)));
    check(isClose(play(player, input, 1), Buffer {1, 100}));

    player.clear();
    player.prepare(rate, blockSize, 1, 1);
    check(isClose(play(player, input, 1), Buffer {1, 100}));
    check(!player.getInfo());
};

auto tCrossfade = test("IRPlayer/crossfadesToAResponseLoadedWhilePlaying") = []
{
    auto player = IRPlayer {plainOptions()};
    check(player.load(makeGain(1.f)));
    player.prepare(rate, blockSize, 1, 1);
    check(isClose(playConstant(player), 1.f));

    check(player.load(makeGain(-0.5f)));
    check(waitForBuild(player));

    auto output = play(player, makeConstant(1, 2 * fadeLength), 1, 50);
    check(movesLinearly(output, 1.f, -0.5f));
};

auto tFromAndToSilence = test("IRPlayer/fadesFromAndToSilence") = []
{
    auto player = IRPlayer {plainOptions()};
    player.prepare(rate, blockSize, 1, 1);

    check(player.load(makeGain(1.f)));
    check(waitForBuild(player));
    auto fadeIn = play(player, makeConstant(1, 2 * fadeLength), 1);
    check(movesLinearly(fadeIn, 0.f, 1.f));

    player.clear();
    check(!player.isBuilding());
    check(!player.getInfo());
    check(player.getTailLengthInSamples() == 0);
    auto fadeOut = play(player, makeConstant(1, 2 * fadeLength), 1);
    check(movesLinearly(fadeOut, 1.f, 0.f));
};

auto tOneFadeAtATime = test("IRPlayer/finishesAFadeBeforeTakingTheNewest") = []
{
    auto player = IRPlayer {plainOptions()};
    check(player.load(makeGain(0.f)));
    player.prepare(rate, blockSize, 1, 1);

    check(player.load(makeGain(1.f)));
    check(waitForBuild(player));
    auto start = play(player, makeConstant(1, blockSize), 1);

    for (auto gain: {5.f, 2.f})
    {
        check(player.load(makeGain(gain)));
        check(waitForBuild(player));
    }

    auto rest = play(player, makeConstant(1, 2 * fadeLength), 1);
    auto fadeEnd = (fadeLength + blockSize - 1) / blockSize * blockSize - blockSize;

    check(isClose(start[0][blockSize - 1], 64.f / fadeLength));
    check(isClose(rest[0][fadeEnd - 1], 1.f));
    check(isClose(rest[0][fadeEnd], 1.f + 1.f / fadeLength));
    check(isClose(rest[0][fadeEnd + fadeLength - 1], 2.f));
};

auto tReset = test("IRPlayer/resetDropsTheTailAndEndsAFade") = []
{
    auto player = IRPlayer {plainOptions()};
    check(player.load(makeResponse(1, 500, 3)));
    player.prepare(rate, blockSize, 1, 1);
    play(player, makeConstant(1, blockSize), 1);

    player.reset();
    check(isClose(play(player, Buffer {1, 600}, 1), Buffer {1, 600}, 0.f));

    check(player.load(makeGain(3.f)));
    check(waitForBuild(player));
    playConstant(player);
    player.reset();
    check(isClose(playConstant(player), 3.f));
};

// Smooth enough to have next to nothing above any rate's Nyquist frequency.
float pulseAt(double seconds)
{
    auto distance = (seconds - 0.005) / 0.0003;
    return static_cast<float>(std::exp(-distance * distance));
}

auto tRates = test("IRPlayer/resamplesTheResponseAtTheSameGain") = []
{
    constexpr auto sourceRate = 44100.0;
    auto pulse = Buffer {1, 882};

    for (auto n = 0; n < pulse.getNumSamples(); ++n)
        pulse[0][n] = pulseAt(n / sourceRate);

    auto player = IRPlayer {plainOptions()};
    check(player.load({std::move(pulse), sourceRate}));

    for (auto playbackRate: {44100.0, 96000.0, 48000.0, 22050.0, 44100.0})
    {
        player.prepare(playbackRate, blockSize, 1, 1);
        check(player.getTailLengthInSamples()
              == static_cast<int>(std::ceil(882 * playbackRate / sourceRate)));

        auto output = play(player, makeImpulse(1, 2500), 1);
        auto expected = std::vector<float>();
        auto gain = static_cast<float>(sourceRate / playbackRate);

        for (auto n = 0; n < 2500; ++n)
            expected.push_back(gain * pulseAt(n / playbackRate));

        check(isClose(output[0], expected, 5.0e-4f));
    }
};

auto tChannels = test("IRPlayer/mapsMonoAndStereoBothWays") = []
{
    auto input = makeNoise(2, 1000, 4);
    auto stereo = makeResponse(2, 300, 5);
    auto mono = makeResponse(1, 300, 6);

    auto average = Buffer {1, 300};
    average.addFrom(stereo.audio.getSingleChannel(0), 0.5f);
    average.addFrom(stereo.audio.getSingleChannel(1), 0.5f);

    auto player = IRPlayer {plainOptions()};
    check(player.load(stereo));
    check(player.getInfo()->numChannels == 2);

    player.prepare(rate, blockSize, 1, 1);
    auto monoInput = input.getSingleChannel(0);
    auto monoOutput = play(player, monoInput, 1);
    check(isClose(monoOutput[0], convolveDirectly(input, 0, average, 0)));

    player.prepare(rate, blockSize, 1, 2);
    auto widened = play(player, monoInput, 2);
    check(isClose(widened[0], convolveDirectly(input, 0, stereo.audio, 0)));
    check(isClose(widened[1], convolveDirectly(input, 0, stereo.audio, 1)));

    check(player.load(mono));
    player.prepare(rate, blockSize, 2, 2);
    auto shared = play(player, input, 2);
    check(isClose(shared[0], convolveDirectly(input, 0, mono.audio, 0)));
    check(isClose(shared[1], convolveDirectly(input, 1, mono.audio, 0)));
};

auto tInPlace = test("IRPlayer/processesInPlaceDuringACrossfade") = []
{
    for (auto numInputs: {1, 2})
    {
        auto input = makeNoise(numInputs, 2 * fadeLength, 7);
        auto separate = IRPlayer {plainOptions()};
        auto inPlace = IRPlayer {plainOptions()};

        for (auto* player: {&separate, &inPlace})
        {
            check(player->load(makeResponse(2, 300, 8)));
            player->prepare(rate, blockSize, numInputs, 2);
            check(player->load(makeResponse(2, 200, 9)));
            check(waitForBuild(*player));
        }

        auto expected = play(separate, input, 2);
        auto audio = Buffer {2, 2 * fadeLength};
        audio.copyFrom(input);

        for (auto start = 0; start < audio.getNumSamples(); start += blockSize)
        {
            auto output = audio.getSubBuffer(start, blockSize);
            auto aliased = output.getChannelSubset(0, numInputs);
            inPlace.process(aliased, output);
        }

        check(isClose(audio, expected, 0.f));
    }
};

auto tQuickLoads = test("IRPlayer/quickLoadsEndOnTheLastWithoutStacking") = []
{
    constexpr auto numLoads = 100;
    auto slowToBuild = Files::LoadedAudio {Buffer {2, 96000}, 44100.0};
    reapAll();

    {
        auto options = plainOptions();
        options.response.quality = SincQuality::best();
        auto player = IRPlayer {options};
        player.prepare(rate, blockSize, 1, 1);

        for (auto n = 0; n < numLoads; ++n)
            check(player.load(slowToBuild));

        check(player.load(makeGain(0.25f)));
        check(waitForBuild(player));
        check(player.getTailLengthInSamples() == 1);
        play(player, makeConstant(1, 2 * fadeLength), 1);
        check(isClose(playConstant(player), 0.25f));
    }

    check(reapAll() < numLoads);
};

auto tPrepareRace = test("IRPlayer/prepareRacingLoadsKeepsTheLatestRate") = []
{
    auto makeLoad = [](int index)
    {
        auto response = makeResponse(1, 480, 10);
        response.audio.applyGain(static_cast<float>(1 + index % 7));
        return response;
    };

    auto player = IRPlayer {plainOptions()};
    auto lastLoad = 0;
    auto finished = std::atomic {false};
    check(player.load(makeLoad(lastLoad)));

    auto loader = std::thread {[&]
                               {
                                   while (!finished)
                                       player.load(makeLoad(++lastLoad));
                               }};

    auto expectedTail = 0;
    auto tailsMatch = true;
    auto playbackRate = 0.0;

    for (auto round = 0; round < 3000; ++round)
    {
        playbackRate = round % 2 == 0 ? 96000.0 : 24000.0;
        expectedTail = round % 2 == 0 ? 960 : 240;
        player.prepare(playbackRate, blockSize, 1, 1);

        for (auto block = 0; block < 4; ++block)
        {
            playConstant(player);
            auto tail = player.getTailLengthInSamples();
            tailsMatch = tailsMatch && tail == expectedTail;
        }
    }

    finished = true;
    loader.join();
    check(tailsMatch);
    check(waitForBuild(player));
    check(player.getTailLengthInSamples() == expectedTail);

    auto fresh = IRPlayer {plainOptions()};
    check(fresh.load(makeLoad(lastLoad)));
    fresh.prepare(playbackRate, blockSize, 1, 1);
    auto expected = play(fresh, makeImpulse(1, 1000), 1);

    check(waitUntil(
        [&]
        {
            play(player, Buffer {1, 8 * fadeLength}, 1);
            return isClose(play(player, makeImpulse(1, 1000), 1), expected);
        }));
};

auto tFull = test("IRPlayer/deliversTheNewestOnceStoppedAudioResumes") = []
{
    auto player = IRPlayer {plainOptions()};
    player.prepare(rate, blockSize, 1, 1);

    for (auto n = 1; n <= 8; ++n)
    {
        check(player.load(makeGain(static_cast<float>(n))));
        check(waitForBuild(player));
    }

    check(waitUntil([&] { return isClose(playConstant(player), 8.f); }));

    for (auto n = 1; n <= 8; ++n)
    {
        check(player.load(makeGain(static_cast<float>(n))));
        check(waitForBuild(player));
    }

    player.clear();
    check(waitUntil([&] { return isClose(playConstant(player), 0.f); }));
};

auto tFullPrepare = test("IRPlayer/prepareTakesWhatStoppedAudioNeverDid") = []
{
    auto player = IRPlayer {plainOptions()};
    player.prepare(rate, blockSize, 1, 1);

    for (auto n = 1; n <= 8; ++n)
    {
        check(player.load(makeGain(static_cast<float>(n))));
        check(waitForBuild(player));
    }

    player.prepare(rate, blockSize, 1, 1);
    check(isClose(playConstant(player), 8.f));

    for (auto n = 1; n <= 8; ++n)
        check(player.load(makeGain(static_cast<float>(-n))));

    player.prepare(rate, blockSize, 1, 1);
    check(isClose(playConstant(player), -8.f));
    play(player, makeConstant(1, 2 * fadeLength), 1);
    check(isClose(playConstant(player), -8.f));
};

auto tRebuilds = test("IRPlayer/buildsOnlyWhenSomethingChanged") = []
{
    auto response = makeResponse(1, 500, 11);
    auto firstOutput = convolveDirectly(
        makeConstant(1, blockSize), 0, response.audio, 0)[blockSize - 1];
    reapAll();

    {
        auto player = IRPlayer {plainOptions()};
        check(player.load(response));

        for (auto repeat = 0; repeat < 5; ++repeat)
        {
            player.prepare(rate, blockSize, 1, 1);
            check(isClose(playConstant(player), firstOutput));
        }

        player.prepare(rate, 2 * blockSize, 1, 1);
        check(isClose(playConstant(player), firstOutput));
    }

    check(reapAll() == 2);
};

auto tBadLoads = test("IRPlayer/aFailedLoadKeepsTheResponse") = []
{
    auto player = IRPlayer {plainOptions()};
    check(player.load(makeGain(0.5f)));
    player.prepare(rate, blockSize, 1, 1);

    auto garbage = std::vector<std::uint8_t>(1000, 0x5A);
    auto notFinite = std::numeric_limits<float>::quiet_NaN();

    check(!player.load(MakeASound::Span<const std::uint8_t> {garbage}));
    check(!player.load(MakeASound::FilePath {"/no/such/response.wav"}));
    check(!player.load(Files::LoadedAudio {}));
    check(!player.load(makeGain(notFinite)));
    check(!player.load(makeGain(1.f, 0.0)));
    check(!player.load(makeGain(1.f, 1.0e12)));

    check(!player.isBuilding());
    check(player.getInfo()->numSamples == 1);
    check(isClose(playConstant(player), 0.5f));
};

std::vector<std::uint8_t> makeWav(const Files::LoadedAudio& audio)
{
    auto sink = Files::MemorySink {};
    auto writer = Files::WavWriter {};
    auto options = Files::WavWriterOptions {};
    options.sampleRate = audio.sampleRate;
    options.numChannels = audio.audio.getNumChannels();
    options.bitDepth = Files::BitDepth::float32;
    check(writer.open(sink, options));
    check(
        writer.write(audio.audio.getChannelPointers(), audio.audio.getNumSamples()));
    check(writer.finish());
    return {sink.getData().begin(), sink.getData().end()};
}

auto tWavBytes = test("IRPlayer/loadsAWavFromBytes") = []
{
    auto audio = makeResponse(2, 300, 12);
    auto wav = makeWav(audio);

    auto player = IRPlayer {plainOptions()};
    check(player.load(MakeASound::Span<const std::uint8_t> {wav}));
    check(player.getInfo()->numSamples == 300);
    check(player.getInfo()->sampleRate == rate);

    player.prepare(rate, blockSize, 2, 2);
    auto output = play(player, makeImpulse(2, 300), 2);
    check(isClose(output, audio.audio));
};

auto tCut = test("IRPlayer/cutsALongResponseWithAFade") = []
{
    auto options = plainOptions();
    options.response.maxSeconds = 0.1;

    auto player = IRPlayer {options};
    check(player.load({makeConstant(1, 48000), rate}));
    player.prepare(rate, blockSize, 1, 1);

    check(player.getInfo()->numSamples == 48000);
    check(player.getInfo()->numSamplesUsed == 4800);
    check(player.getTailLengthInSamples() == 4800);

    auto output = play(player, makeImpulse(1, 6000), 1);
    check(isClose(output[0][3839], 1.f));
    check(isClose(output[0][4320], 0.5f, 0.01f));
    check(isClose(output[0][4799], 0.f, 0.01f));
    check(isClose(output[0][4800], 0.f));
};

auto tLongWav = test("IRPlayer/decodesNoMoreOfAWavThanItPlays") = []
{
    constexpr auto numFrames = 400000;
    auto wav = makeWav(makeResponse(2, numFrames, 14));
    auto bytes = MakeASound::Span<const std::uint8_t> {wav};
    auto options = IRPlayerOptions {};
    options.response.maxSeconds = 0.1;

    auto limited = IRPlayer {options};
    auto loaded = false;
    auto stats =
        FilesTestHelpers::allocationsIn([&] { loaded = limited.load(bytes); });
    check(loaded);
    check(stats.total < numFrames * sizeof(float) / 2);

    auto decodedInFull = IRPlayer {options};
    check(decodedInFull.load(*Files::loadAudioFile(bytes)));

    for (auto* player: {&limited, &decodedInFull})
    {
        check(player->getInfo()->numSamples == numFrames);
        check(player->getInfo()->numSamplesUsed == 4800);
        player->prepare(rate, blockSize, 2, 2);
    }

    auto impulse = makeImpulse(2, 6000);
    check(isClose(play(limited, impulse, 2), play(decodedInFull, impulse, 2), 0.f));
};

// Loads within the limit of failsToBuildUnder, and resamples to six times the size.
constexpr auto failsToBuildUnder = std::size_t {100000};

Files::LoadedAudio makeResponseGrowingWhenResampled()
{
    auto audio = makeGain(1.f, 8000.0);
    audio.audio.setSize(1, 10000);
    audio.audio.fill(1.0e-4f);
    return audio;
}

auto tWorkerFailure = test("IRPlayer/aBuildWithoutMemoryKeepsWhatPlayed") = []
{
    auto player = IRPlayer {plainOptions()};
    check(player.load(makeGain(0.5f)));
    player.prepare(rate, blockSize, 1, 1);
    auto growing = makeResponseGrowingWhenResampled();

    {
        auto limit = FilesTestHelpers::ScopedAllocationLimit {failsToBuildUnder};
        check(player.load(growing));
        check(waitForBuild(player));
    }

    check(player.getTailLengthInSamples() == 1);
    check(isClose(playConstant(player), 0.5f));

    check(player.load(makeGain(0.25f)));
    check(waitForBuild(player));
    play(player, makeConstant(1, 2 * fadeLength), 1);
    check(isClose(playConstant(player), 0.25f));
};

auto tPrepareFailure = test("IRPlayer/loadsAfterAPrepareWithoutMemory") = []
{
    auto player = IRPlayer {plainOptions()};
    check(player.load(makeGain(0.5f)));
    player.prepare(rate, 2 * blockSize, 1, 1);
    check(player.load(makeResponseGrowingWhenResampled()));
    check(waitForBuild(player));
    auto threw = false;

    {
        auto limit = FilesTestHelpers::ScopedAllocationLimit {failsToBuildUnder};

        try
        {
            player.prepare(2.0 * rate, blockSize, 1, 1);
        }
        catch (const std::bad_alloc&)
        {
            threw = true;
        }
    }

    check(threw);
    check(!player.isBuilding());
    check(player.getTailLengthInSamples() == 0);
    check(isClose(playConstant(player), 0.f, 0.f));

    check(player.load(makeGain(0.25f, 2.0 * rate)));
    check(waitForBuild(player));
    play(player, makeConstant(1, 4 * fadeLength), 1);
    check(isClose(playConstant(player), 0.25f));

    check(player.load(makeResponseGrowingWhenResampled()));
    player.prepare(2.0 * rate, blockSize, 1, 1);
    check(player.getTailLengthInSamples() == 120000);
};

auto tFewerOutputs = test("IRPlayer/isSilentWithFewerOutputsDuringAFade") = []
{
    auto player = IRPlayer {plainOptions()};
    check(player.load(makeGain(1.f)));
    player.prepare(rate, blockSize, 2, 2);
    check(player.load(makeGain(0.5f)));
    check(waitForBuild(player));

    auto input = makeConstant(2, 4 * blockSize);
    check(!isClose(play(player, input, 2), Buffer {2, 4 * blockSize}));
    check(isClose(play(player, input, 1), Buffer {1, 4 * blockSize}, 0.f));
};

auto tNormalised = test("IRPlayer/normalisesTheLoudestChannelsEnergy") = []
{
    auto audio = Buffer {2, 100};
    audio[0].fill(0.8f);
    audio[1].fill(0.2f);

    auto player = IRPlayer {};
    check(player.load({std::move(audio), rate}));
    player.prepare(rate, blockSize, 2, 2);
    auto output = play(player, makeImpulse(2, 100), 2);
    check(isClose(output[0][50], 0.1f));
    check(isClose(output[1][50], 0.025f));

    check(player.load({Buffer {1, 100}, rate}));
    player.prepare(rate, blockSize, 2, 2);
    check(isClose(play(player, makeImpulse(2, 100), 2), Buffer {2, 100}, 0.f));
};

auto tNormalisedRates = test("IRPlayer/normalisesAlikeWhateverTheSourceRate") = []
{
    auto playPulseSampledAt = [](double sourceRate)
    {
        auto pulse = Buffer {1, static_cast<int>(0.02 * sourceRate)};

        for (auto n = 0; n < pulse.getNumSamples(); ++n)
            pulse[0][n] = pulseAt(n / sourceRate);

        auto player = IRPlayer {};
        check(player.load({std::move(pulse), sourceRate}));
        player.prepare(rate, blockSize, 1, 1);
        return play(player, makeImpulse(1, 1000), 1);
    };

    auto reference = playPulseSampledAt(48000.0);
    auto energy = 0.0;

    for (auto sample: reference[0])
        energy += static_cast<double>(sample) * sample;

    check(std::abs(energy - 1.0) < 1.0e-3);

    for (auto sourceRate: {44100.0, 96000.0})
        check(isClose(playPulseSampledAt(sourceRate), reference, 5.0e-4f));
};

auto tDestruction = test("IRPlayer/canBeDestroyedMidBuild") = []
{
    auto slowToBuild = Files::LoadedAudio {Buffer {2, 96000}, 44100.0};

    for (auto round = 0; round < 40; ++round)
    {
        auto player = IRPlayer {plainOptions()};
        player.prepare(rate, blockSize, 2, 2);
        check(player.load(slowToBuild));
        std::this_thread::sleep_for(std::chrono::microseconds {250 * round});
    }

    reapAll();
};

auto tThreads = test("IRPlayer/audioLoadsAndClearsRunTogether") = []
{
    auto player = IRPlayer {plainOptions()};
    player.prepare(rate, blockSize, 2, 2);
    auto finished = std::atomic {false};

    auto audio = std::thread {[&]
                              {
                                  auto block = makeConstant(2, blockSize);

                                  while (!finished)
                                  {
                                      block.fill(1.f);
                                      player.process(block, block);
                                  }
                              }};

    for (auto round = 0; round < 300; ++round)
    {
        if (round % 10 == 9)
            player.clear();
        else
            check(player.load(makeResponse(1 + round % 2, 100 + round, 13)));

        player.isBuilding();
        player.getInfo();
        reapAll();

        if (round % 3 == 0)
            check(waitForBuild(player));
    }

    check(player.load(makeGain(0.75f)));
    check(waitForBuild(player));
    finished = true;
    audio.join();

    check(waitUntil(
        [&]
        {
            auto output = play(player, makeConstant(2, blockSize), 2);
            return isClose(output[1][blockSize - 1], 0.75f);
        }));
};

IRPlayerOptions optionsCalling(const eacp::Callback& onResponseChanged)
{
    auto options = plainOptions();
    options.onResponseChanged = onResponseChanged;
    return options;
}

// Every tail read by the callback, on the message thread.
struct ObservedPlayer
{
    void observe()
    {
        check(eacp::Threads::isMainThread());
        tails.push_back(player.getTailLengthInSamples());
    }

    std::vector<int> takeTails()
    {
        check(eacp::Threads::flushMessageThread());
        return std::exchange(tails, {});
    }

    std::vector<int> tails;
    IRPlayer player {optionsCalling([this] { observe(); })};
};

using Tails = std::vector<int>;

auto tNotifies = test("IRPlayer/tellsTheMessageThreadOfEachNewResponse") = []
{
    auto observed = ObservedPlayer {};
    auto& player = observed.player;
    check(player.load(makeResponse(1, 480, 20)));
    check(observed.takeTails().empty());

    player.prepare(rate, blockSize, 1, 1);
    check(observed.tails.empty());
    check(observed.takeTails() == Tails {480});
    check(player.getTailLengthInSeconds() == 0.01);

    player.prepare(rate, blockSize, 1, 1);
    check(observed.takeTails().empty());

    check(player.load(makeResponse(1, 240, 21)));
    check(waitForBuild(player));
    check(observed.tails.empty());
    check(observed.takeTails() == Tails {240});

    player.prepare(2.0 * rate, blockSize, 1, 1);
    check(observed.takeTails() == Tails {480});
    check(player.getTailLengthInSeconds() == 0.005);

    player.clear();
    check(observed.tails.empty());
    check(observed.takeTails() == Tails {0});
    check(player.getTailLengthInSeconds() == 0.0);
};

auto tCoalesces = test("IRPlayer/quickChangesShareOneNotification") = []
{
    auto observed = ObservedPlayer {};
    auto& player = observed.player;
    player.prepare(rate, blockSize, 1, 1);

    for (auto length: {100, 200, 300})
    {
        check(player.load(makeResponse(1, length, 22)));
        check(waitForBuild(player));
        player.clear();
    }

    check(player.load(makeResponse(1, 400, 22)));
    check(waitForBuild(player));
    check(observed.takeTails() == Tails {400});
};

auto tNoneAfter = test("IRPlayer/notifiesNobodyOnceDestroyed") = []
{
    auto numCalls = 0;

    for (auto round = 0; round < 40; ++round)
    {
        auto player = IRPlayer {optionsCalling([&] { ++numCalls; })};
        player.prepare(rate, blockSize, 1, 1);
        check(player.load(makeResponse(1, 480, 23)));

        if (round % 2 == 0)
            check(waitForBuild(player));
    }

    check(eacp::Threads::flushMessageThread());
    check(numCalls == 0);
};

auto tLoadsInside = test("IRPlayer/aNotificationMayLoadAgain") = []
{
    auto tails = Tails {};
    auto player = std::unique_ptr<IRPlayer> {};

    auto loadShorter = [&]
    {
        auto tail = player->getTailLengthInSamples();
        tails.push_back(tail);

        if (tail > 100)
            check(player->load(makeResponse(1, tail - 100, 24)));
        else if (tail > 0)
            player->clear();
    };

    player = std::make_unique<IRPlayer>(optionsCalling(loadShorter));
    check(player->load(makeResponse(1, 300, 24)));
    player->prepare(rate, blockSize, 1, 1);

    check(eacp::Threads::runEventLoopUntil([&] { return tails.size() >= 4; },
                                           eacp::Time::MS {30000},
                                           eacp::Time::MS {1}));
    check(eacp::Threads::flushMessageThread());
    check(tails == Tails {300, 200, 100, 0});
};

auto tDestroysInside = test("IRPlayer/aNotificationMayDestroyThePlayer") = []
{
    auto numCalls = 0;
    auto player = std::unique_ptr<IRPlayer> {};
    auto destroy = [&]
    {
        check(player->load(makeResponse(1, 200, 25)));
        player.reset();
        ++numCalls;
    };

    player = std::make_unique<IRPlayer>(optionsCalling(destroy));
    player->prepare(rate, blockSize, 1, 1);
    check(player->load(makeResponse(1, 100, 25)));

    check(eacp::Threads::runEventLoopUntil([&] { return player == nullptr; },
                                           eacp::Time::MS {30000},
                                           eacp::Time::MS {1}));
    check(eacp::Threads::flushMessageThread());
    check(numCalls == 1);
};

auto tRaceNotified = test("IRPlayer/prepareRacingLoadsNotifiesOfTheLastTail") = []
{
    auto observed = ObservedPlayer {};
    auto& player = observed.player;
    check(player.load(makeResponse(1, 480, 26)));
    player.prepare(rate, blockSize, 1, 1);
    check(observed.takeTails() == Tails {480});

    auto numFinished = std::atomic {0};

    auto loader = std::thread {[&]
                               {
                                   for (auto n = 0; n < 500; ++n)
                                       player.load(makeResponse(1, 480 + n, 26));

                                   ++numFinished;
                               }};

    auto preparer = std::thread {
        [&]
        {
            for (auto n = 1; n <= 500; ++n)
                player.prepare(n % 2 == 0 ? rate : 2.0 * rate, blockSize, 1, 1);

            ++numFinished;
        }};

    check(eacp::Threads::runEventLoopUntil([&] { return numFinished == 2; },
                                           eacp::Time::MS {60000},
                                           eacp::Time::MS {1}));
    loader.join();
    preparer.join();
    check(waitForBuild(player));
    check(eacp::Threads::flushMessageThread());

    check(!observed.tails.empty() && observed.tails.back() == 979);
    check(std::ranges::find(observed.tails, 0) == observed.tails.end());
    check(player.getTailLengthInSamples() == 979);

    observed.tails.clear();
    check(observed.takeTails().empty());
};
} // namespace
} // namespace IRPlayerTests
