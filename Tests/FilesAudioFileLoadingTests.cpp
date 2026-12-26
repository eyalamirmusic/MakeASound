// Tests for Files::loadAudioFile: a WAV from memory, a source and a file, an AIFF,
// and what loads nothing. The FLAC cases are in FilesAudioFileLoadingFlacTests.cpp.

#include "FilesTestHelpers.h"

#include <eacp/Core/Utils/Files.h>

#include <algorithm>

namespace FilesAudioFileLoadingTests
{
using namespace nano;
using namespace FilesTestHelpers;

using Files::loadAudioFile;
using MakeASound::FilePath;

namespace
{
// Longer than one of the loader's reads, so the frames are put together from two.
constexpr auto longFrames = 70000;

Bytes wavOf(const Channels& channels, double sampleRate)
{
    auto options = Files::WavWriterOptions {};
    options.sampleRate = sampleRate;
    options.numChannels = (int) channels.size();
    options.bitDepth = Files::BitDepth::float32;
    return writeToMemory(options, channels);
}

Bytes aiffOf(const Channels& channels, double sampleRate)
{
    auto options = Files::AiffWriterOptions {};
    options.sampleRate = sampleRate;
    options.numChannels = (int) channels.size();
    options.bitDepth = Files::BitDepth::float32;
    return writeToMemory(options, channels);
}

bool holds(const std::optional<Files::LoadedAudio>& loaded,
           const Channels& channels,
           double sampleRate)
{
    if (!loaded || loaded->sampleRate != sampleRate
        || loaded->audio.getNumChannels() != (int) channels.size())
        return false;

    auto held = Channels();

    for (auto channel = 0; channel < loaded->audio.getNumChannels(); ++channel)
    {
        auto* start = loaded->audio.getChannelPointer(channel);
        held.emplace_back(start, start + loaded->audio.getNumSamples());
    }

    return sameBits(held, channels);
}

auto tWavFromMemory = test("Files/Loading/wavFromMemory") = []
{
    auto channels = synthetic(2, longFrames, 11);
    auto bytes = wavOf(channels, 44100.0);

    check(holds(loadAudioFile(bytes), channels, 44100.0));

    auto source = Files::MemorySource(bytes);
    check(holds(loadAudioFile(source), channels, 44100.0));
};

auto tAiffFromMemory = test("Files/Loading/aiffFromMemory") = []
{
    auto channels = synthetic(1, 500, 12);
    auto bytes = aiffOf(channels, 48000.0);
    check(holds(loadAudioFile(bytes), channels, 48000.0));
};

auto tWavFromFile = test("Files/Loading/wavFromFile") = []
{
    auto dir = FilePath::tempDirectory() / "MakeASoundFilesLoadingTests";
    eacp::Files::createDirectories(dir);
    auto path = dir / "wavFromFile.wav";
    auto channels = synthetic(2, 300, 13);

    auto sink = Files::FileSink(path);
    auto bytes = wavOf(channels, 96000.0);
    check(sink.write(bytes));
    check(sink.close());

    check(holds(loadAudioFile(path), channels, 96000.0));
    check(!loadAudioFile(dir / "missing.wav"));
};

auto tLimit = test("Files/Loading/aLengthLimitCutsWhatIsDecoded") = []
{
    constexpr auto rate = 1000.0;
    auto channels = synthetic(2, longFrames, 15);
    auto bytes = wavOf(channels, rate);

    for (auto seconds: {-1.0, 0.0, 0.0015, 1.0, 66.0, 69.9995, 70.0, 1.0e300})
    {
        auto numFrames =
            std::clamp(std::ceil(seconds * rate), 1.0, (double) longFrames);
        auto expected = channels;

        for (auto& channel: expected)
            channel.resize((std::size_t) numFrames);

        auto loaded = loadAudioFile(bytes, seconds);
        check(holds(loaded, expected, rate));
        check(loaded && loaded->numFramesInFile == longFrames);
    }

    check(loadAudioFile(bytes)->numFramesInFile == longFrames);

    auto stats = allocationsIn([&] { loadAudioFile(bytes, 0.1); });
    check(stats.total < 100000);
};

auto tGarbage = test("Files/Loading/garbageLoadsNothing") = []
{
    auto empty = Bytes();
    check(!loadAudioFile(empty));

    auto shorterThanAMarker = Bytes {'f', 'L', 'a'};
    check(!loadAudioFile(shorterThanAMarker));

    auto garbage = Bytes(1000, 0xa5);
    check(!loadAudioFile(garbage));

    auto flacMarkerOnly = Bytes {'f', 'L', 'a', 'C'};
    flacMarkerOnly.resize(200, 0);
    check(!loadAudioFile(flacMarkerOnly));

    auto headerOnly = slice(wavOf(synthetic(1, 100, 14), 44100.0), 0, 20);
    check(!loadAudioFile(headerOnly));
};

auto tNoAudio = test("Files/Loading/noFramesOrChannelsLoadNothing") = []
{
    auto noFrames = riffFile({riffChunk("fmt ", plainFormat(1, 1, 44100, 16)),
                              riffChunk("data", Bytes())});
    check(!loadAudioFile(noFrames));

    auto noChannels = riffFile({riffChunk("fmt ", plainFormat(1, 0, 44100, 16)),
                                riffChunk("data", Bytes(64, 1))});
    check(!loadAudioFile(noChannels));
};
} // namespace
} // namespace FilesAudioFileLoadingTests
