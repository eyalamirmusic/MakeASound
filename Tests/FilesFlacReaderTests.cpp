// Tests for Files::FlacReader (only with MAKEASOUND_BUILD_FLAC) on the fixtures in
// FlacFixture.h: the format, bit-exact samples, reading anywhere, the frames outside
// the stream, damaged, truncated and hostile files, how much of the source those
// make it read, what fails to open, and that our own code does not allocate while
// reading.

#include "FilesTestHelpers.h"
#include "FlacFixture.h"

#include <MakeASound/Files/FlacReader.h>
#include <MakeASound/Files/FlacWriter.h>

#include <algorithm>
#include <string>
#include <utility>

namespace FilesFlacReaderTests
{
using namespace nano;
using namespace FilesTestHelpers;

using Files::FlacReader;
using Files::MemorySource;

namespace
{
namespace Fixture = FlacFixture;

using IntChannels = std::vector<std::vector<std::int32_t>>;

constexpr auto streamInfoStart = 8;

Bytes stereo16Bytes()
{
    return Bytes(std::begin(Fixture::stereo16), std::end(Fixture::stereo16));
}

Bytes mono24Bytes()
{
    return Bytes(std::begin(Fixture::mono24), std::end(Fixture::mono24));
}

struct Opened
{
    explicit Opened(const Bytes& bytes)
        : source(Bytes(bytes))
    {
        ok = reader.open(source);
    }

    MemorySource source;
    FlacReader reader;
    bool ok = false;
};

IntChannels expectedStereo16()
{
    auto channels = IntChannels(2);

    for (auto channel = 0; channel < 2; ++channel)
        for (auto frame = 0; frame < Fixture::stereo16Frames; ++frame)
            channels[(std::size_t) channel].push_back(
                Fixture::stereo16At(channel, frame) * 65536);

    return channels;
}

IntChannels expectedMono24()
{
    auto channels = IntChannels(1);

    for (auto frame = 0; frame < Fixture::mono24Frames; ++frame)
        channels[0].push_back(Fixture::mono24At(frame) * 256);

    return channels;
}

IntChannels expectedMono8()
{
    auto channels = IntChannels(1);

    for (auto frame = 0; frame < Fixture::mono8Frames; ++frame)
        channels[0].push_back(Fixture::mono8At(frame) * 16777216);

    return channels;
}

IntChannels expectedStereo32()
{
    auto channels = IntChannels(2);

    for (auto channel = 0; channel < 2; ++channel)
        for (auto frame = 0; frame < Fixture::stereo32Frames; ++frame)
            channels[(std::size_t) channel].push_back(
                Fixture::stereo32At(channel, frame));

    return channels;
}

struct FixtureFile
{
    Bytes bytes;
    IntChannels expected;
    double sampleRate;
    int bitDepth;
};

std::vector<FixtureFile> fixtureFiles()
{
    auto mono8 = Bytes(std::begin(Fixture::mono8), std::end(Fixture::mono8));
    auto stereo32 =
        Bytes(std::begin(Fixture::stereo32), std::end(Fixture::stereo32));

    return {{stereo16Bytes(), expectedStereo16(), 44100.0, 16},
            {mono24Bytes(), expectedMono24(), 48000.0, 24},
            {mono8, expectedMono8(), 22050.0, 8},
            {stereo32, expectedStereo32(), 96000.0, 32}};
}

template <typename Sample>
struct Destination
{
    Destination(int numChannels, int count)
        : channels((std::size_t) numChannels,
                   std::vector<Sample>((std::size_t) count, Sample {7}))
    {
        for (auto& channel: channels)
            pointers.push_back(channel.data());
    }

    std::vector<std::vector<Sample>> channels;
    std::vector<Sample*> pointers;
};

IntChannels readFrames(FlacReader& reader, std::int64_t start, int count)
{
    auto dest = Destination<std::int32_t>(reader.numChannels(), count);
    check(reader.readInt32(start, count, dest.pointers.data()));
    return dest.channels;
}

// The frames of 'whole' from 'start', with zeros outside it.
IntChannels window(const IntChannels& whole, std::int64_t start, int count)
{
    auto part = IntChannels();

    for (auto& channel: whole)
    {
        auto& out = part.emplace_back();

        for (auto frame = start; frame < start + count; ++frame)
        {
            auto isInside = frame >= 0 && frame < (std::int64_t) channel.size();
            out.push_back(isInside ? channel[(std::size_t) frame] : 0);
        }
    }

    return part;
}

void silence(IntChannels& channels, int start, int end)
{
    for (auto& channel: channels)
        std::fill(channel.begin() + start, channel.begin() + end, 0);
}

void checkReadsAnywhere(FlacReader& reader, const IntChannels& expected)
{
    auto lcg = Lcg(17);
    auto numFrames = (std::uint32_t) reader.numFrames();

    for (auto i = 0; i < 200; ++i)
    {
        auto start = (std::int64_t) (lcg.next() / 7 % (numFrames + 200)) - 100;
        auto count = (int) (lcg.next() / 7 % (i % 10 == 0 ? 9000 : 700));
        check(readFrames(reader, start, count) == window(expected, start, count));

        auto readsOn = i % 3 == 0;

        if (readsOn)
            check(readFrames(reader, start + count, 300)
                  == window(expected, start + count, 300));
    }
}

void checkClosed(const FlacReader& reader)
{
    check(!reader.isOpen());
    check(reader.numChannels() == 0 && reader.numFrames() == 0);
    check(reader.sampleRate() == 0.0 && reader.bitDepth() == 0);
}

// The byte each audio frame of the stereo fixture starts at.
std::vector<int> stereo16FrameBytes(const Bytes& bytes)
{
    auto starts = std::vector<int>();

    for (auto i = 0; i + 5 < (int) bytes.size(); ++i)
    {
        auto* at = bytes.data() + i;
        auto isSync = at[0] == 0xff && at[1] == 0xf8;

        auto isNextFrameNumber = at[4] == starts.size();

        if (isSync && isNextFrameNumber)
            starts.push_back(i);
    }

    return starts;
}

auto tFormat = test("Files/FlacReader/theFormatIsTheEncodedOne") = []
{
    for (auto& fixture: fixtureFiles())
    {
        auto file = Opened(fixture.bytes);
        check(file.ok && file.reader.isOpen());
        check(file.reader.numChannels() == (int) fixture.expected.size());
        check(file.reader.sampleRate() == fixture.sampleRate);
        check(file.reader.bitDepth() == fixture.bitDepth);
        check(file.reader.numFrames() == (std::int64_t) fixture.expected[0].size());
    }
};

auto tContent = test("Files/FlacReader/decodesBitExactly") = []
{
    for (auto& fixture: fixtureFiles())
    {
        auto file = Opened(fixture.bytes);
        check(file.ok);
        check(readAllInt32(file.reader) == fixture.expected);

        auto asFloat = Channels();

        for (auto& channel: fixture.expected)
        {
            auto& out = asFloat.emplace_back();

            for (auto sample: channel)
                out.push_back(Files::int32ToFloat(sample));
        }

        check(sameBits(readAll(file.reader), asFloat));
    }
};

auto tSeek = test("Files/FlacReader/aReadAnywhereMatchesReadingThrough") = []
{
    for (auto& fixture: fixtureFiles())
    {
        auto file = Opened(fixture.bytes);
        check(file.ok);
        checkReadsAnywhere(file.reader, fixture.expected);
    }
};

auto tOutside = test("Files/FlacReader/framesOutsideTheStreamReadAsZero") = []
{
    auto file = Opened(stereo16Bytes());
    check(file.ok);

    auto expected = expectedStereo16();
    constexpr auto end = std::int64_t {Fixture::stereo16Frames};
    constexpr auto lowest = std::numeric_limits<std::int64_t>::min();
    constexpr auto highest = std::numeric_limits<std::int64_t>::max();

    for (auto start:
         {std::int64_t {-10}, std::int64_t {-20}, end - 5, end, end + 100})
        check(readFrames(file.reader, start, 20) == window(expected, start, 20));

    for (auto start: {lowest, highest - 20})
        check(readFrames(file.reader, start, 20)
              == IntChannels(2, std::vector<std::int32_t>(20)));

    auto all = readFrames(file.reader, -50, Fixture::stereo16Frames + 100);
    check(all == window(expected, -50, Fixture::stereo16Frames + 100));
};

auto tSkipped = test("Files/FlacReader/aNullChannelIsSkipped") = []
{
    auto file = Opened(stereo16Bytes());
    check(file.ok);

    constexpr auto count = Fixture::stereo16Frames + 20;
    auto expected = window(expectedStereo16(), -10, count);

    for (auto skipped: {0, 1})
    {
        auto kept = 1 - skipped;
        auto dest = Destination<std::int32_t>(2, count);
        dest.pointers[(std::size_t) skipped] = nullptr;
        check(file.reader.readInt32(-10, count, dest.pointers.data()));
        check(dest.channels[(std::size_t) kept] == expected[(std::size_t) kept]);
        check(dest.channels[(std::size_t) skipped][0] == 7);
    }
};

auto tArguments = test("Files/FlacReader/readArgumentErrorsLeaveDestUntouched") = []
{
    auto file = Opened(stereo16Bytes());
    check(file.ok);

    auto floats = Destination<float>(2, 10);
    auto ints = Destination<std::int32_t>(2, 10);

    check(!file.reader.read(0, -1, floats.pointers.data()));
    check(!file.reader.readInt32(0, -1, ints.pointers.data()));
    check(!file.reader.read(0, 10, nullptr));
    check(!file.reader.readInt32(0, 10, nullptr));
    check(file.reader.read(0, 0, floats.pointers.data()));

    auto closed = FlacReader();
    check(!closed.read(0, 10, floats.pointers.data()));
    check(!closed.readInt32(0, 10, ints.pointers.data()));

    check(floats.channels == Channels(2, std::vector<float>(10, 7.f)));
    check(ints.channels == IntChannels(2, std::vector<std::int32_t>(10, 7)));
};

auto tRejects = test("Files/FlacReader/whatIsNotFlacFailsToOpen") = []
{
    auto wavOptions = Files::WavWriterOptions {};
    wavOptions.numChannels = 1;
    auto bytes = stereo16Bytes();
    auto cutInStreamInfo = Bytes(bytes.begin(), bytes.begin() + 20);
    auto cutInComment = Bytes(bytes.begin(), bytes.begin() + 60);
    auto magicThenGarbage = Bytes(200, 0x42);
    std::copy_n(bytes.begin(), 4, magicThenGarbage.begin());

    auto wav = writeToMemory(wavOptions, synthetic(1, 100, 1));
    check(!wav.empty());

    for (auto& notFlac: {Bytes(),
                         Bytes(64, 0x42),
                         wav,
                         magicThenGarbage,
                         cutInStreamInfo,
                         cutInComment})
    {
        auto file = Opened(notFlac);
        check(!file.ok);
        checkClosed(file.reader);
    }

    // Audio frames with no STREAMINFO before them.
    auto audio = stereo16FrameBytes(bytes)[0];
    check(!Opened(Bytes(bytes.begin() + audio, bytes.end())).ok);
};

auto tBadStreamInfo = test("Files/FlacReader/anImpossibleStreamInfoFailsToOpen") = []
{
    auto opensWith = [](int offset, std::uint8_t clearedBits, std::uint8_t setBits)
    {
        auto bytes = stereo16Bytes();
        auto& byte = bytes[(std::size_t) (streamInfoStart + offset)];
        byte = (std::uint8_t) ((byte & ~clearedBits) | setBits);
        return Opened(bytes).ok;
    };

    check(opensWith(0, 0, 0));

    // The largest block size, 4096: 0.
    check(!opensWith(2, 0xff, 0));

    // Bits per sample, 16: 1.
    check(!opensWith(13, 0xf0, 0));

    // The sample rate, 44100: 0.
    auto bytes = stereo16Bytes();
    bytes[streamInfoStart + 10] = 0;
    bytes[streamInfoStart + 11] = 0;
    bytes[streamInfoStart + 12] &= 0x0f;
    check(!Opened(bytes).ok);
};

Bytes withoutLength(Bytes bytes)
{
    bytes[streamInfoStart + 13] &= 0xf0;
    std::fill_n(bytes.begin() + streamInfoStart + 14, 4, std::uint8_t {0});
    return bytes;
}

IntChannels noise16(int numChannels, int numFrames)
{
    auto lcg = Lcg(29);
    auto channels = IntChannels((std::size_t) numChannels);

    for (auto& channel: channels)
        for (auto frame = 0; frame < numFrames; ++frame)
            channel.push_back(((int) (lcg.next() >> 16) - 32768) * 65536);

    return channels;
}

Bytes encoded16(const IntChannels& channels)
{
    auto options = Files::FlacWriterOptions();
    options.numChannels = (int) channels.size();
    options.bitDepth = Files::BitDepth::pcm16;

    auto pointers = std::vector<const std::int32_t*>();

    for (auto& channel: channels)
        pointers.push_back(channel.data());

    auto sink = Files::MemorySink();
    auto writer = Files::FlacWriter();
    check(writer.open(sink, options));
    check(writer.writeInt32(pointers.data(), (int) channels[0].size()));
    check(writer.finish());
    return sink.takeData();
}

void checkUnknownLength(int numChannels, int numFrames)
{
    auto expected = noise16(numChannels, numFrames);
    auto file = Opened(withoutLength(encoded16(expected)));
    auto label = std::to_string(numChannels) + " channels, "
                 + std::to_string(numFrames) + " frames, found "
                 + std::to_string(file.reader.numFrames());

    check(file.ok && file.reader.numFrames() == numFrames, label);
    check(readAllInt32(file.reader) == expected, label);
}

auto tUnknownShort =
    test("Files/FlacReader/anUnknownLengthIncludesAShortLastBlock") = []
{ checkUnknownLength(1, 4096 + 100); };

auto tUnknownSweep =
    test("Files/FlacReader/anUnknownLengthIsFoundForAnyLastBlock") = []
{
    for (auto numChannels: {1, 2})
        for (auto wholeBlocks = 1; wholeBlocks <= 6; ++wholeBlocks)
            for (auto rest: {0, 1, 15, 16, 100, 400, 1000, 2048, 3000, 4095})
                checkUnknownLength(numChannels, 4096 * wholeBlocks + rest);
};

auto tUnknownTruncated =
    test("Files/FlacReader/anUnknownLengthIsWhatATruncatedFileDecodes") = []
{
    auto bytes = withoutLength(stereo16Bytes());
    auto starts = stereo16FrameBytes(bytes);
    check(starts.size() == 4);

    for (auto wholeBlocks: {1, 2, 3})
    {
        auto cut = bytes;
        cut.resize((std::size_t) starts[(std::size_t) wholeBlocks] + 500);

        auto numFrames = wholeBlocks * Fixture::stereo16BlockFrames;
        auto file = Opened(cut);
        check(file.ok && file.reader.numFrames() == numFrames);
        checkReadsAnywhere(file.reader, window(expectedStereo16(), 0, numFrames));
    }
};

auto tUnknownLength =
    test("Files/FlacReader/anUnknownLengthIsFoundFromTheAudio") = []
{
    auto stereo = Opened(withoutLength(stereo16Bytes()));
    check(stereo.ok && stereo.reader.numFrames() == Fixture::stereo16Frames);
    checkReadsAnywhere(stereo.reader, expectedStereo16());

    auto mono = Opened(withoutLength(mono24Bytes()));
    check(mono.ok && mono.reader.numFrames() == Fixture::mono24Frames);
    checkReadsAnywhere(mono.reader, expectedMono24());

    // No audio at all, so no length to find.
    auto header = withoutLength(stereo16Bytes());
    header.resize((std::size_t) stereo16FrameBytes(header)[0]);
    check(!Opened(header).ok);
};

Bytes withLength(Bytes bytes, std::int64_t numFrames)
{
    bytes = withoutLength(std::move(bytes));
    bytes[streamInfoStart + 13] |= (std::uint8_t) (numFrames >> 32);

    for (auto i = 0; i < 4; ++i)
        bytes[(std::size_t) (streamInfoStart + 14 + i)] =
            (std::uint8_t) (numFrames >> (24 - 8 * i));

    return bytes;
}

constexpr auto impossibleLengths = {
    std::int64_t {100000000}, std::int64_t {0x7fffffff}, std::int64_t {0xfffffffff}};

auto tImpossibleLengthNoAudio =
    test("Files/FlacReader/aStatedLengthWithNoAudioFailsToOpen") = []
{
    for (auto stated: impossibleLengths)
    {
        auto header = withLength(stereo16Bytes(), stated);
        header.resize((std::size_t) stereo16FrameBytes(header)[0]);

        auto file = Opened(header);
        check(!file.ok, std::to_string(stated));
        checkClosed(file.reader);
    }
};

void checkFindsLength(const Bytes& bytes, const IntChannels& expected)
{
    auto file = Opened(bytes);
    auto isTrueLength = file.reader.numFrames() == (std::int64_t) expected[0].size();
    check(file.ok);
    check(isTrueLength, std::to_string(file.reader.numFrames()));

    if (isTrueLength)
    {
        check(readAllInt32(file.reader) == expected);
        checkReadsAnywhere(file.reader, expected);
    }
}

auto tImpossibleLength =
    test("Files/FlacReader/aStatedLengthTheFileCannotHoldIsFoundFromTheAudio") = []
{
    for (auto stated: impossibleLengths)
    {
        checkFindsLength(withLength(stereo16Bytes(), stated), expectedStereo16());
        checkFindsLength(withLength(mono24Bytes(), stated), expectedMono24());
    }
};

auto tPossibleLength =
    test("Files/FlacReader/aStatedLengthTheFileCouldHoldIsKept") = []
{
    constexpr auto stated = 3 * Fixture::stereo16BlockFrames;
    constexpr auto smallestStereoFrame = 10;

    auto bytes = withLength(stereo16Bytes(), stated);
    auto audio = stereo16FrameBytes(bytes)[0];
    bytes.resize((std::size_t) (audio + 3 * smallestStereoFrame));

    auto file = Opened(bytes);
    check(file.ok && file.reader.numFrames() == stated);
    check(readAllInt32(file.reader)
          == IntChannels(2, std::vector<std::int32_t>(stated)));

    bytes.pop_back();
    check(!Opened(bytes).ok);
};

auto tTruncated = test("Files/FlacReader/aTruncatedFileReadsAsFarAsItsBytesGo") = []
{
    auto bytes = stereo16Bytes();
    auto starts = stereo16FrameBytes(bytes);
    check(starts.size() == 4);

    for (auto wholeBlocks: {0, 1, 2, 3})
    {
        auto cut = bytes;
        cut.resize((std::size_t) starts[(std::size_t) wholeBlocks] + 500);

        auto expected = expectedStereo16();
        silence(expected,
                wholeBlocks * Fixture::stereo16BlockFrames,
                Fixture::stereo16Frames);

        auto through = Opened(cut);
        check(through.ok && through.reader.numFrames() == Fixture::stereo16Frames);
        check(readAllInt32(through.reader) == expected);

        auto anywhere = Opened(cut);
        checkReadsAnywhere(anywhere.reader, expected);
    }
};

class ChangingSource : public Files::ByteSource
{
public:
    explicit ChangingSource(const Bytes& bytes)
        : source(Bytes(bytes))
        , visibleBytes(source.size())
    {
    }

    std::int64_t size() const noexcept override { return visibleBytes; }

    int read(std::int64_t offset,
             MakeASound::Span<std::uint8_t> dest) noexcept override
    {
        if (isFailing || offset >= visibleBytes)
            return 0;

        auto got = source.read(offset, dest);
        return (int) std::min<std::int64_t>(got, visibleBytes - offset);
    }

    void resize(std::int64_t numBytes) noexcept { visibleBytes = numBytes; }
    void setFailing(bool shouldFail) noexcept { isFailing = shouldFail; }

private:
    MemorySource source;
    std::int64_t visibleBytes;
    bool isFailing = false;
};

// Calls checkShrunk(cutByte, expected) for cuts at a block's start and inside it.
template <typename Check>
void forEachCut(int fewestWholeBlocks, Check&& checkShrunk)
{
    auto starts = stereo16FrameBytes(stereo16Bytes());
    check(starts.size() == 4);

    for (auto wholeBlocks = fewestWholeBlocks; wholeBlocks < 4; ++wholeBlocks)
    {
        auto expected = expectedStereo16();
        silence(expected,
                wholeBlocks * Fixture::stereo16BlockFrames,
                Fixture::stereo16Frames);

        for (auto bytesInside: {0, 500})
            checkShrunk(starts[(std::size_t) wholeBlocks] + bytesInside, expected);
    }
}

auto tShrunk =
    test("Files/FlacReader/aSourceShrunkAfterOpenReadsAsFarAsItsBytesGo") = []
{
    forEachCut(0,
               [](int cutByte, const IntChannels& expected)
               {
                   auto source = ChangingSource(stereo16Bytes());
                   auto reader = FlacReader();
                   check(reader.open(source));

                   source.resize(cutByte);
                   check(readAllInt32(reader) == expected);
                   checkReadsAnywhere(reader, expected);
               });
};

auto tShrunkBetween =
    test("Files/FlacReader/aSourceShrunkBetweenReadsReadsAsFarAsItsBytesGo") = []
{
    forEachCut(1,
               [](int cutByte, const IntChannels& expected)
               {
                   auto source = ChangingSource(stereo16Bytes());
                   auto reader = FlacReader();
                   check(reader.open(source));
                   check(readFrames(reader, 0, 1000) == window(expected, 0, 1000));

                   source.resize(cutByte);
                   constexpr auto rest = Fixture::stereo16Frames - 1000;
                   check(readFrames(reader, 1000, rest)
                         == window(expected, 1000, rest));
                   check(readAllInt32(reader) == expected);
               });
};

auto tOutage = test("Files/FlacReader/aSourceOutageNeverCrashesOrHangs") = []
{
    constexpr auto block = Fixture::stereo16BlockFrames;
    auto expected = expectedStereo16();

    auto checkOutage = [&](auto&& startOutage, auto&& endOutage)
    {
        auto source = ChangingSource(stereo16Bytes());
        auto reader = FlacReader();
        check(reader.open(source));
        check(readFrames(reader, 0, block) == window(expected, 0, block));

        startOutage(source);
        readFrames(reader, block, block);
        readFrames(reader, 3 * block, 100);
        readFrames(reader, 0, Fixture::stereo16Frames);

        endOutage(source);
        readFrames(reader, 0, Fixture::stereo16Frames);
        readFrames(reader, block, block);
    };

    checkOutage([](ChangingSource& source) { source.setFailing(true); },
                [](ChangingSource& source) { source.setFailing(false); });

    auto wholeSize = (std::int64_t) sizeof(Fixture::stereo16);
    checkOutage([](ChangingSource& source) { source.resize(0); },
                [=](ChangingSource& source) { source.resize(wholeSize); });
};

auto tMissing = test("Files/FlacReader/aMissingBlockReadsAsZero") = []
{
    auto bytes = stereo16Bytes();
    auto starts = stereo16FrameBytes(bytes);
    check(starts.size() == 4);
    bytes.erase(bytes.begin() + starts[1], bytes.begin() + starts[2]);

    auto expected = expectedStereo16();
    silence(
        expected, Fixture::stereo16BlockFrames, 2 * Fixture::stereo16BlockFrames);

    auto file = Opened(bytes);
    check(file.ok);
    check(readAllInt32(file.reader) == expected);
    checkReadsAnywhere(file.reader, expected);
};

auto tDamaged =
    test("Files/FlacReader/aDamagedBlockReadsAsZeroAndTheRestDecodes") = []
{
    auto starts = stereo16FrameBytes(stereo16Bytes());
    check(starts.size() == 4);

    for (auto block: {0, 1, 2, 3})
    {
        // In the frame's header, and in its audio.
        for (auto offset: {2, 700})
        {
            auto bytes = stereo16Bytes();
            bytes[(std::size_t) (starts[(std::size_t) block] + offset)] ^= 0x55;

            auto expected = expectedStereo16();
            auto start = block * Fixture::stereo16BlockFrames;
            silence(expected,
                    start,
                    std::min(start + Fixture::stereo16BlockFrames,
                             Fixture::stereo16Frames));

            auto through = Opened(bytes);
            check(through.ok);
            check(readAllInt32(through.reader) == expected);

            auto anywhere = Opened(bytes);
            checkReadsAnywhere(anywhere.reader, expected);
        }
    }
};

std::uint32_t crcOf(const Bytes& bytes, std::uint32_t polynomial, int width)
{
    auto topBit = 1u << (width - 1);
    auto value = 0u;

    for (auto byte: bytes)
    {
        value ^= (std::uint32_t) byte << (width - 8);

        for (auto bit = 0; bit < 8; ++bit)
            value = (value & topBit) != 0 ? (value << 1) ^ polynomial : value << 1;
    }

    return value & ((topBit << 1) - 1u);
}

struct FrameFormat
{
    int blockFrames = 0;
    int numChannels = 1;
    int bitDepth = 16;
};

// A header with a correct CRC-8; 'number' is one coded number, at least one byte.
ByteWriter frameHeader(std::uint32_t sync, const FrameFormat& format, Bytes number)
{
    constexpr auto blockSizeIn16Bits = 0x70u;
    auto depthCode = format.bitDepth == 8    ? 1u
                     : format.bitDepth == 16 ? 4u
                     : format.bitDepth == 24 ? 6u
                                             : 7u;
    auto channelCode = (std::uint32_t) format.numChannels - 1;

    auto header = ByteWriter();
    header.u16be(sync).u8(blockSizeIn16Bits).u8(channelCode << 4 | depthCode << 1);
    header.bytes.insert(header.bytes.end(), number.begin(), number.end());
    header.u16be((std::uint32_t) format.blockFrames - 1);
    return header.u8(crcOf(header.bytes, 0x07u, 8));
}

constexpr auto fixedBlockSync = 0xfff8u;
constexpr auto variableBlockSync = 0xfff9u;

// A valid frame that holds 'value' throughout.
Bytes constantFrame(std::uint32_t sync,
                    const FrameFormat& format,
                    const Bytes& number,
                    std::uint32_t value)
{
    constexpr auto constantSubframe = 0u;
    auto frame = frameHeader(sync, format, number);

    for (auto channel = 0; channel < format.numChannels; ++channel)
        frame.u8(constantSubframe).be(value, format.bitDepth / 8);

    return frame.u16be(crcOf(frame.bytes, 0x8005u, 16)).bytes;
}

Bytes streamHeader(const FrameFormat& format, std::int64_t numFrames)
{
    constexpr auto lastBlockIsStreamInfo = 0x80u;
    constexpr auto streamInfoBytes = 34;
    auto blockFrames = (std::uint32_t) format.blockFrames;
    auto rateChannelsDepthLength =
        std::uint64_t {44100} << 44 | (std::uint64_t) (format.numChannels - 1) << 41
        | (std::uint64_t) (format.bitDepth - 1) << 36 | (std::uint64_t) numFrames;

    auto header = ByteWriter();
    header.u32be(0x664c6143u).u8(lastBlockIsStreamInfo).be(streamInfoBytes, 3);
    header.u16be(blockFrames).u16be(blockFrames).be(0, 6);
    header.be(rateChannelsDepthLength, 8).be(0, 8).be(0, 8);
    return header.bytes;
}

void append(Bytes& bytes, const Bytes& more)
{
    bytes.insert(bytes.end(), more.begin(), more.end());
}

auto tHugeDecodedLength =
    test("Files/FlacReader/aDecodedLengthTheFileCannotHoldFailsToOpen") = []
{
    constexpr auto mono = FrameFormat {4096, 1, 16};
    const auto sample0x7fff0000 = Bytes {0xfd, 0xbf, 0xbf, 0xb0, 0x80, 0x80};
    const auto sample0 = Bytes {0};

    auto huge = streamHeader(mono, 0);
    append(huge, constantFrame(variableBlockSync, mono, sample0x7fff0000, 1));
    auto file = Opened(huge);
    check(!file.ok, std::to_string(file.reader.numFrames()));
    checkClosed(file.reader);

    auto honest = streamHeader(mono, 0);
    append(honest, constantFrame(variableBlockSync, mono, sample0, 1));
    checkFindsLength(honest, {std::vector<std::int32_t>(4096, 65536)});
};

auto tContradicting =
    test("Files/FlacReader/validFramesThatContradictStreamInfoReadAsZero") = []
{
    constexpr auto streamInfoBlock = Fixture::stereo16BlockFrames;
    const auto blockNumber1 = Bytes {1};
    auto starts = stereo16FrameBytes(stereo16Bytes());
    check(starts.size() == 4);

    auto withBlock1 = [&](const FrameFormat& format)
    {
        auto bytes = stereo16Bytes();
        auto frame = constantFrame(fixedBlockSync, format, blockNumber1, 1);
        bytes.erase(bytes.begin() + starts[1], bytes.begin() + starts[2]);
        bytes.insert(bytes.begin() + starts[1], frame.begin(), frame.end());
        return bytes;
    };

    auto expected = expectedStereo16();

    for (auto& channel: expected)
        std::fill_n(channel.begin() + streamInfoBlock, streamInfoBlock, 65536);

    checkFindsLength(withBlock1({streamInfoBlock, 2, 16}), expected);
    silence(expected, streamInfoBlock, 2 * streamInfoBlock);

    for (auto& format: {FrameFormat {2 * streamInfoBlock, 2, 16},
                        FrameFormat {65535, 2, 16},
                        FrameFormat {streamInfoBlock, 1, 16},
                        FrameFormat {streamInfoBlock, 3, 16},
                        FrameFormat {streamInfoBlock, 8, 16},
                        FrameFormat {streamInfoBlock, 2, 8},
                        FrameFormat {streamInfoBlock, 2, 24}})
        checkFindsLength(withBlock1(format), expected);
};

class CountingSource : public Files::ByteSource
{
public:
    explicit CountingSource(Bytes bytes)
        : source(std::move(bytes))
    {
    }

    std::int64_t size() const noexcept override { return source.size(); }

    int read(std::int64_t offset,
             MakeASound::Span<std::uint8_t> dest) noexcept override
    {
        auto got = source.read(offset, dest);
        bytesRead += got;
        return got;
    }

    std::int64_t takeBytesRead() noexcept { return std::exchange(bytesRead, 0); }

private:
    MemorySource source;
    std::int64_t bytesRead = 0;
};

// Frame headers that each make a decoder read a whole verbatim block, which then
// fails its CRC-16.
Bytes poison(int numBytes, int blockFrames)
{
    constexpr auto verbatimSubframe = 0x02u;
    auto unit = frameHeader(fixedBlockSync, {blockFrames, 1, 32}, {0});
    unit.u8(verbatimSubframe);

    auto bytes = Bytes();

    while ((int) bytes.size() < numBytes)
        append(bytes, unit.bytes);

    return bytes;
}

constexpr auto decoderBufferBytes = 8192;
constexpr auto smallSourceAllowance = 16 << 20;

std::int64_t mostBytesInOnePass(const CountingSource& source)
{
    return 4 * source.size() + smallSourceAllowance + decoderBufferBytes;
}

std::int64_t mostBytesInOneSeek(int largestBlockBytes)
{
    return 256 * std::int64_t {largestBlockBytes} + smallSourceAllowance
           + decoderBufferBytes;
}

constexpr auto poisonBytes = 65536;

auto tPoisonedOpen =
    test("Files/FlacReader/findingTheLengthOfAPoisonedFileIsBounded") = []
{
    auto bytes = streamHeader({65535, 1, 32}, 0);
    append(bytes, poison(poisonBytes, 65535));

    auto source = CountingSource(bytes);
    auto reader = FlacReader();
    check(!reader.open(source));

    auto got = source.takeBytesRead();
    check(got <= mostBytesInOnePass(source), std::to_string(got));
};

auto tPoisonedRead = test("Files/FlacReader/readingAPoisonedFileIsBounded") = []
{
    constexpr auto numBlocks = 200;

    for (auto blockFrames: {65535, 1000})
    {
        auto bytes = streamHeader({blockFrames, 1, 32}, numBlocks * blockFrames);
        append(bytes, poison(poisonBytes, blockFrames));

        auto source = CountingSource(bytes);
        auto reader = FlacReader();
        check(reader.open(source));

        auto mostInOneRead =
            mostBytesInOneSeek(4 * blockFrames) + mostBytesInOnePass(source);
        auto total = std::int64_t {0};
        source.takeBytesRead();

        for (auto block = 0; block < numBlocks; ++block)
        {
            check(readFrames(reader, std::int64_t {block} * blockFrames, 512)
                  == IntChannels(1, std::vector<std::int32_t>(512)));

            auto got = source.takeBytesRead();
            check(got <= mostInOneRead, std::to_string(got));
            total += got;
        }

        constexpr auto mostFailedReads = 9;
        check(total <= mostFailedReads * mostInOneRead, std::to_string(total));
    }
};

Bytes stereo16WithPoisonedBlock1(int numBytes)
{
    auto bytes = stereo16Bytes();
    auto starts = stereo16FrameBytes(bytes);
    check(starts.size() == 4);

    auto region = poison(numBytes, 65535);
    bytes.erase(bytes.begin() + starts[1], bytes.begin() + starts[2]);
    bytes.insert(bytes.begin() + starts[1], region.begin(), region.end());
    return bytes;
}

auto tPoisonedBlock =
    test("Files/FlacReader/aPoisonedBlockReadsAsZeroAndTheRestDecodes") = []
{
    auto expected = expectedStereo16();
    silence(
        expected, Fixture::stereo16BlockFrames, 2 * Fixture::stereo16BlockFrames);

    checkFindsLength(stereo16WithPoisonedBlock1(1000), expected);
};

auto tExhausted =
    test("Files/FlacReader/healthyBlocksDecodeAfterASearchIsGivenUp") = []
{
    constexpr auto block = Fixture::stereo16BlockFrames;
    auto expected = expectedStereo16();
    auto file = Opened(stereo16WithPoisonedBlock1(poisonBytes));
    check(file.ok);

    for (auto round = 0; round < 3; ++round)
    {
        check(readFrames(file.reader, block, block)
              == IntChannels(2, std::vector<std::int32_t>(block)));
        check(readFrames(file.reader, 0, block) == window(expected, 0, block));
        check(readFrames(file.reader, 1000, 500) == window(expected, 1000, 500));
    }
};

auto tReopen = test("Files/FlacReader/openingAgainForgetsThePreviousFile") = []
{
    auto file = Opened(stereo16Bytes());
    check(file.ok);
    readFrames(file.reader, 5000, 100);

    auto mono = MemorySource(mono24Bytes());
    check(file.reader.open(mono));
    check(file.reader.numChannels() == 1 && file.reader.bitDepth() == 24);
    check(readAllInt32(file.reader) == expectedMono24());

    auto garbage = MemorySource(Bytes(64, 0x42));
    check(!file.reader.open(garbage));
    checkClosed(file.reader);

    auto again = MemorySource(stereo16Bytes());
    check(file.reader.open(again));
    check(readAllInt32(file.reader) == expectedStereo16());
};

auto tNoAllocations =
    test("Files/FlacReader/ourOwnCodeDoesNotAllocateWhileReading") = []
{
    auto file = Opened(stereo16Bytes());
    check(file.ok);

    auto floats = Destination<float>(2, Fixture::stereo16Frames);
    auto ints = Destination<std::int32_t>(2, Fixture::stereo16Frames);
    auto skipped = std::vector<float*> {floats.pointers[0], nullptr};

    auto stats = allocationsIn(
        [&]
        {
            file.reader.read(-5, 300, floats.pointers.data());
            file.reader.read(295, 5000, skipped.data());
            file.reader.read(13000, 50, floats.pointers.data());
            file.reader.read(100, 50, floats.pointers.data());
            file.reader.readInt32(0, Fixture::stereo16Frames, ints.pointers.data());
            file.reader.readInt32(6000, 4000, ints.pointers.data());
            file.reader.read(
                Fixture::stereo16Frames + 10, 10, floats.pointers.data());
        });

    check(stats.count == 0);
};

auto tHostile = test("Files/FlacReader/flippedBytesNeverCrashOrHang") = []
{
    auto exercise = [](const Bytes& bytes)
    {
        auto file = Opened(bytes);

        if (!file.ok)
            return;

        auto dest = Destination<std::int32_t>(file.reader.numChannels(), 600);
        auto numFrames = file.reader.numFrames();

        for (auto start: {std::int64_t {0},
                          std::int64_t {4000},
                          numFrames / 2,
                          numFrames - 300,
                          std::int64_t {1000}})
            check(file.reader.readInt32(start, 600, dest.pointers.data()));
    };

    auto lcg = Lcg(5);

    for (auto& original: {stereo16Bytes(), mono24Bytes()})
    {
        constexpr auto metadataBytes = 90;

        for (auto i = 0; i < (int) original.size(); i += i < metadataBytes ? 1 : 37)
        {
            for (auto flip: {0xffu, 1u << (lcg.next() >> 29)})
            {
                auto bytes = original;
                bytes[(std::size_t) i] ^= (std::uint8_t) flip;
                exercise(bytes);
            }
        }

        for (auto i = 0; i < 200; ++i)
        {
            auto bytes = original;

            for (auto flips = 0; flips < 20; ++flips)
                bytes[(lcg.next() >> 8) % bytes.size()] ^=
                    (std::uint8_t) (lcg.next() >> 24);

            std::copy_n(original.begin(), metadataBytes, bytes.begin());
            exercise(bytes);
        }
    }
};
} // namespace
} // namespace FilesFlacReaderTests
