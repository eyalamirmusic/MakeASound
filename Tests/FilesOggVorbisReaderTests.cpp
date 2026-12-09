// Tests for Files::OggVorbisReader (only with MAKEASOUND_BUILD_OGG_VORBIS) on the
// fixture in OggVorbisFixture.h: the format, the decoded content against the tone
// it was encoded from, seeking, the frames outside the stream, what fails to
// open, and that read() never allocates.

#include "FilesTestHelpers.h"
#include "OggVorbisFixture.h"

#include <MakeASound/Files/OggVorbisReader.h>

#include <algorithm>
#include <cmath>

namespace FilesOggVorbisReaderTests
{
using namespace nano;
using namespace FilesTestHelpers;

using Files::MemorySource;
using Files::OggVorbisReader;

namespace
{
namespace Fixture = OggVorbisFixture;

Bytes fixtureBytes()
{
    return Bytes(std::begin(Fixture::toneOgg), std::end(Fixture::toneOgg));
}

struct Opened
{
    explicit Opened(const Bytes& bytes)
        : source(Bytes(bytes))
    {
        ok = reader.open(source);
    }

    MemorySource source;
    OggVorbisReader reader;
    bool ok = false;
};

// Reads 'count' frames from 'start' into one vector per channel.
Channels readFrames(OggVorbisReader& reader, std::int64_t start, int count)
{
    auto channels =
        Channels((std::size_t) reader.numChannels(), std::vector<float>(count, 7.f));
    auto dest = std::vector<float*>();

    for (auto& channel: channels)
        dest.push_back(channel.data());

    check(reader.read(start, count, dest.data()));
    return channels;
}

double rms(const std::vector<float>& values)
{
    auto sum = 0.0;

    for (auto value: values)
        sum += (double) value * value;

    return std::sqrt(sum / (double) values.size());
}

auto tFormat = test("Files/OggVorbis/theFormatIsTheEncodedOne") = []
{
    auto file = Opened(fixtureBytes());
    check(file.ok && file.reader.isOpen());
    check(file.reader.numChannels() == Fixture::numChannels);
    check(file.reader.sampleRate() == Fixture::sampleRate);
    check(file.reader.numFrames() == Fixture::numFrames);
};

auto tContent = test("Files/OggVorbis/decodesCloseToTheEncodedTone") = []
{
    auto file = Opened(fixtureBytes());
    check(file.ok);

    auto audio = readFrames(file.reader, 0, Fixture::numFrames);
    auto error = std::vector<float>((std::size_t) Fixture::numFrames);

    for (auto i = 0; i < Fixture::numFrames; ++i)
        error[(std::size_t) i] = audio[0][(std::size_t) i] - Fixture::leftAt(i);

    // A lossy codec at its lowest quality: the tone's level, a small error, and a
    // right channel that stays close to silent.
    check(std::abs(rms(audio[0]) - Fixture::amplitude / std::sqrt(2.0)) < 0.02);
    check(rms(error) < 0.05);
    check(rms(audio[1]) < 0.01);
};

auto tSeek = test("Files/OggVorbis/aReadAnywhereMatchesReadingThrough") = []
{
    auto file = Opened(fixtureBytes());
    check(file.ok);

    auto whole = readFrames(file.reader, 0, Fixture::numFrames);

    // Backwards, forwards, and on from where the last read stopped.
    for (auto start: {1234, 17, 1500, 1600})
    {
        auto part = readFrames(file.reader, start, 100);

        for (auto channel = 0; channel < Fixture::numChannels; ++channel)
            for (auto i = 0; i < 100; ++i)
                check(std::abs(part[(std::size_t) channel][(std::size_t) i]
                               - whole[(std::size_t) channel]
                                      [(std::size_t) (start + i)])
                      < 1e-4f);
    }
};

auto tOutside = test("Files/OggVorbis/framesOutsideTheStreamReadAsZero") = []
{
    auto file = Opened(fixtureBytes());
    check(file.ok);

    auto whole = readFrames(file.reader, 0, Fixture::numFrames);

    auto before = readFrames(file.reader, -10, 20);
    for (auto i = 0; i < 10; ++i)
        check(before[0][(std::size_t) i] == 0.f && before[1][(std::size_t) i] == 0.f);
    for (auto i = 10; i < 20; ++i)
        check(std::abs(before[0][(std::size_t) i] - whole[0][(std::size_t) i - 10])
              < 1e-4f);

    auto after = readFrames(file.reader, Fixture::numFrames - 5, 10);
    for (auto i = 5; i < 10; ++i)
        check(after[0][(std::size_t) i] == 0.f && after[1][(std::size_t) i] == 0.f);

    auto past = readFrames(file.reader, Fixture::numFrames + 100, 10);
    for (auto value: past[0])
        check(value == 0.f);
};

auto tSkipped = test("Files/OggVorbis/aNullChannelIsSkipped") = []
{
    auto file = Opened(fixtureBytes());
    check(file.ok);

    auto whole = readFrames(file.reader, 0, Fixture::numFrames);
    auto right = std::vector<float>(Fixture::numFrames, 7.f);
    auto dest = std::vector<float*> {nullptr, right.data()};

    check(file.reader.read(0, Fixture::numFrames, dest.data()));

    for (auto i = 0; i < Fixture::numFrames; ++i)
        check(std::abs(right[(std::size_t) i] - whole[1][(std::size_t) i]) < 1e-4f);
};

auto tRejects = test("Files/OggVorbis/whatIsNotOggVorbisFailsToOpen") = []
{
    check(!Opened(Bytes()).ok);
    check(!Opened(Bytes(64, 0x42)).ok);

    // An Ogg page header and nothing a decoder can use.
    auto oggGarbage = Bytes {'O', 'g', 'g', 'S'};
    oggGarbage.resize(200, 0x42);
    check(!Opened(oggGarbage).ok);

    // Cut inside the headers.
    auto bytes = fixtureBytes();
    check(!Opened(Bytes(bytes.begin(), bytes.begin() + 100)).ok);

    // Failing leaves it closed, every accessor at its default.
    auto file = Opened(Bytes(64, 0x42));
    check(!file.reader.isOpen());
    check(file.reader.numChannels() == 0 && file.reader.numFrames() == 0);
    check(file.reader.sampleRate() == 0.0);

    auto dest = std::vector<float>(10, 7.f);
    auto* channel = dest.data();
    check(!file.reader.read(0, 10, &channel));
    check(dest[0] == 7.f);
};

auto tReopen = test("Files/OggVorbis/openingAgainForgetsThePreviousFile") = []
{
    auto file = Opened(fixtureBytes());
    check(file.ok);

    auto garbage = MemorySource(Bytes(64, 0x42));
    check(!file.reader.open(garbage));
    check(!file.reader.isOpen() && file.reader.numFrames() == 0);

    auto again = MemorySource(fixtureBytes());
    check(file.reader.open(again));
    check(file.reader.numFrames() == Fixture::numFrames);
};

auto tNoAllocations = test("Files/OggVorbis/readingNeverAllocates") = []
{
    auto file = Opened(fixtureBytes());
    check(file.ok);

    auto channels = Channels(2, std::vector<float>(Fixture::numFrames));
    auto dest = std::vector<float*> {channels[0].data(), channels[1].data()};
    auto skipped = std::vector<float*> {channels[0].data(), nullptr};

    auto stats = allocationsIn(
        [&]
        {
            file.reader.read(-5, 300, dest.data());
            file.reader.read(295, 1000, skipped.data());
            file.reader.read(100, 50, dest.data());
            file.reader.read(Fixture::numFrames + 10, 10, dest.data());
        });

    check(stats.count == 0);
};
} // namespace
} // namespace FilesOggVorbisReaderTests
