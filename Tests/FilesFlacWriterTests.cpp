// Tests for Files::FlacWriter (only with MAKEASOUND_BUILD_FLAC): the header at open()
// and after finish(), bit-exact round trips through FlacReader, the call errors,
// refusing and throwing sinks, and that our own code does not allocate while writing
// (the hook sees operator new, not libFLAC's malloc). The compressed bytes are not
// pinned: they may differ between platforms and libFLAC versions.

#include "FilesTestHelpers.h"

#include <MakeASound/Files/FlacReader.h>
#include <MakeASound/Files/FlacWriter.h>

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace FilesFlacWriterTests
{
using namespace nano;
using namespace FilesTestHelpers;

using Files::BitDepth;
using Files::FlacReader;
using Files::FlacWriter;
using Files::FlacWriterOptions;
using Files::MemorySink;
using Files::MemorySource;

constexpr auto noLimit = std::numeric_limits<std::int64_t>::max();

FlacWriterOptions makeOptions(int channels, double rate, BitDepth depth)
{
    auto options = FlacWriterOptions {};
    options.numChannels = channels;
    options.sampleRate = rate;
    options.bitDepth = depth;
    return options;
}

struct StreamInfo
{
    explicit StreamInfo(const Bytes& file, std::size_t start = 0)
    {
        if (file.size() < start + 42)
            return;

        auto at = [&](std::size_t offset)
        { return (std::uint64_t) file[start + offset]; };

        isFlac = textAt(file, start, 4) == "fLaC" && (at(4) & 0x7f) == 0
                 && at(5) == 0 && at(6) == 0 && at(7) == 34;
        minFrameBytes = (int) (at(12) << 16 | at(13) << 8 | at(14));
        maxFrameBytes = (int) (at(15) << 16 | at(16) << 8 | at(17));
        sampleRate = (int) (at(18) << 12 | at(19) << 4 | at(20) >> 4);
        numChannels = (int) (at(20) >> 1 & 7) + 1;
        bits = (int) ((at(20) & 1) << 4 | at(21) >> 4) + 1;
        numFrames = (std::int64_t) ((at(21) & 15) << 32 | at(22) << 24 | at(23) << 16
                                    | at(24) << 8 | at(25));
        hasMd5 = std::any_of(file.begin() + (std::ptrdiff_t) start + 26,
                             file.begin() + (std::ptrdiff_t) start + 42,
                             [](std::uint8_t byte) { return byte != 0; });
    }

    bool isFlac = false;
    int minFrameBytes = -1;
    int maxFrameBytes = -1;
    int sampleRate = 0;
    int numChannels = 0;
    int bits = 0;
    std::int64_t numFrames = -1;
    bool hasMd5 = false;
};

struct Opened
{
    explicit Opened(Bytes bytes)
        : source(std::move(bytes))
    {
        ok = reader.open(source);
    }

    MemorySource source;
    FlacReader reader;
    bool ok = false;
};

Channels expectedAfter(BitDepth depth, Channels channels)
{
    for (auto& channel: channels)
        for (auto& x: channel)
        {
            auto v = Files::floatToInt32(x);
            x = Files::int32ToFloat(depth == BitDepth::pcm16 ? (v >> 16) * 65536
                                                             : (v >> 8) * 256);
        }

    return channels;
}

Bytes writeUnevenly(const FlacWriterOptions& options, const Channels& input)
{
    auto sink = MemorySink();
    auto writer = FlacWriter();
    check(writer.open(sink, options));

    const int sizes[] = {1, 7, 1024, 1025, 0, 3000, 4096};
    auto numFrames = (int) input[0].size();
    auto turn = 0;

    for (auto done = 0; done < numFrames;)
    {
        auto count = std::min(numFrames - done, sizes[turn++ % 7]);
        auto pointers = pointersTo(input);

        for (auto& pointer: pointers)
            pointer += done;

        check(writer.write(pointers.data(), count));
        done += count;
        check(writer.framesWritten() == done);
    }

    check(writer.finish());
    check(sink.position() == (std::int64_t) sink.getData().size());
    return sink.takeData();
}

struct SinkError : std::runtime_error
{
    SinkError()
        : std::runtime_error("sink")
    {
    }
};

// Refuses, or throws at, writes past 'limit', writes over earlier bytes unless
// 'overwrites', and every seek after the first 'seeksLeft'.
class TroubledSink : public MemorySink
{
public:
    explicit TroubledSink(std::int64_t limitToUse, bool throwsToUse = false)
        : limit(limitToUse)
        , throws(throwsToUse)
    {
    }

    bool write(MakeASound::Span<const std::uint8_t> bytes) override
    {
        auto isOverwrite = position() < (std::int64_t) getData().size();

        if ((std::int64_t) bytes.getSize() > limit - position()
            || (isOverwrite && !overwrites))
            return refuse();

        return MemorySink::write(bytes);
    }

    bool seek(std::int64_t newPosition) override
    {
        if (seeksLeft == 0)
            return refuse();

        --seeksLeft;
        return MemorySink::seek(newPosition);
    }

    bool refuse() const
    {
        if (throws)
            throw SinkError();

        return false;
    }

    std::int64_t limit;
    bool throws;
    bool overwrites = true;
    int seeksLeft = std::numeric_limits<int>::max();
};

// Only tracks its position, so it never allocates.
class CountingSink : public Files::ByteSink
{
public:
    bool write(MakeASound::Span<const std::uint8_t> bytes) override
    {
        writePosition += (std::int64_t) bytes.getSize();
        extent = std::max(extent, writePosition);
        return true;
    }

    bool seek(std::int64_t newPosition) override
    {
        if (newPosition < 0 || newPosition > extent)
            return false;

        writePosition = newPosition;
        return true;
    }

    std::int64_t position() const noexcept override { return writePosition; }

    std::int64_t writePosition = 0;
    std::int64_t extent = 0;
};

template <typename Fn>
bool throwsSinkError(Fn&& fn)
{
    try
    {
        fn();
    }
    catch (const SinkError&)
    {
        return true;
    }

    return false;
}

// --- The header ---------------------------------------------------------------

auto tOpenWritesHeader = test("Files/FlacWriter/openWritesAValidEmptyFile") = []
{
    auto sink = MemorySink();
    auto writer = FlacWriter();
    check(writer.open(sink, makeOptions(6, 96000.7, BitDepth::pcm24)));
    check(writer.isOpen());
    check(writer.framesWritten() == 0);

    auto checkHeader = [&]
    {
        auto info = StreamInfo(sink.getData());
        check(info.isFlac);
        check(info.sampleRate == 96000);
        check(info.numChannels == 6);
        check(info.bits == 24);
        check(info.numFrames == 0);
        check(info.minFrameBytes == 0);
        check(info.maxFrameBytes == 0);
    };

    checkHeader();
    auto atOpen = sink.getData();

    check(writer.finish());
    check(!writer.isOpen());
    checkHeader();
    check(sink.getData() == atOpen);
    check(sink.position() == (std::int64_t) atOpen.size());
};

auto tEmptyAfterPrefix =
    test("Files/FlacWriter/anEmptyFileAfterOtherBytesKeepsItsHeader") = []
{
    auto sink = MemorySink();
    auto prefix = Bytes {9, 9, 9, 9, 9};
    check(sink.write(prefix));

    auto writer = FlacWriter();
    check(writer.open(sink, makeOptions(2, 48000.0, BitDepth::pcm16)));
    auto atOpen = sink.getData();

    check(writer.finish());
    check(sink.getData() == atOpen);
    check(sink.position() == (std::int64_t) atOpen.size());
};

auto tFinishedHeader = test("Files/FlacWriter/finishStoresTheLengthAndMd5") = []
{
    for (auto numFrames: {1, 101, 4096, 10007})
    {
        auto input = Channels(2, std::vector<float>((std::size_t) numFrames, 0.25f));
        auto info = StreamInfo(writeWithWriter<FlacWriter>(
            makeOptions(2, 44100.0, BitDepth::pcm16), input));
        check(info.isFlac);
        check(info.sampleRate == 44100);
        check(info.numChannels == 2);
        check(info.bits == 16);
        check(info.numFrames == numFrames);
        check(info.hasMd5);
    }
};

auto tHeaderOffset = test("Files/FlacWriter/headerStartsAtTheSinkPosition") = []
{
    auto sink = MemorySink();
    auto prefix = Bytes {9, 9, 9, 9, 9};
    check(sink.write(prefix));

    auto input = synthetic(2, 5000, 4);
    auto pointers = pointersTo(input);
    auto writer = FlacWriter();
    check(writer.open(sink, makeOptions(2, 48000.0, BitDepth::pcm16)));
    check(writer.write(pointers.data(), 5000));
    check(writer.finish());

    auto& file = sink.getData();
    check(sink.position() == (std::int64_t) file.size());
    check(slice(file, 0, 5) == prefix);

    auto info = StreamInfo(file, 5);
    check(info.isFlac && info.numFrames == 5000 && info.hasMd5);

    auto opened = Opened(Bytes(file.begin() + 5, file.end()));
    check(opened.ok);
    check(sameBits(readAll(opened.reader), expectedAfter(BitDepth::pcm16, input)));
};

// --- Samples ------------------------------------------------------------------

auto tRoundTrips =
    test("Files/FlacWriter/writerToReaderPerDepthAndChannelCount") = []
{
    for (auto depth: {BitDepth::pcm16, BitDepth::pcm24})
        for (auto channels: {1, 2, 3, 6, 8})
            for (auto numFrames: {101, 10007})
            {
                auto input =
                    synthetic(channels, numFrames, (std::uint32_t) channels + 10);
                input[0][10] = std::numeric_limits<float>::quiet_NaN();

                auto file = Opened(
                    writeUnevenly(makeOptions(channels, 88200.0, depth), input));
                check(file.ok);
                check(file.reader.numChannels() == channels);
                check(file.reader.numFrames() == numFrames);
                check(file.reader.sampleRate() == 88200.0);
                check(file.reader.bitDepth()
                      == (depth == BitDepth::pcm16 ? 16 : 24));
                check(sameBits(readAll(file.reader), expectedAfter(depth, input)));
            }
};

auto tRates = test("Files/FlacWriter/everyStorableRateRoundTrips") = []
{
    auto input = synthetic(2, 5000, 6);

    for (auto rate: {1.0, 11025.0, 65537.0, 192000.0, 655360.0, 1048575.0})
    {
        auto file = Opened(writeWithWriter<FlacWriter>(
            makeOptions(2, rate, BitDepth::pcm24), input));
        check(file.ok);
        check(file.reader.sampleRate() == rate);
        check(sameBits(readAll(file.reader), expectedAfter(BitDepth::pcm24, input)));
    }
};

auto tInt32 = test("Files/FlacWriter/int32IsShiftedToTheDepth") = []
{
    constexpr auto lowest = std::numeric_limits<std::int32_t>::min();
    constexpr auto highest = std::numeric_limits<std::int32_t>::max();
    auto input = std::vector<std::int32_t> {
        lowest, highest, 0, -1, 1, 0x12345678, -0x12345678};
    const std::int32_t* channels[] = {input.data(), nullptr};

    for (auto depth: {BitDepth::pcm16, BitDepth::pcm24})
    {
        auto sink = MemorySink();
        auto writer = FlacWriter();
        check(writer.open(sink, makeOptions(2, 48000.0, depth)));
        check(writer.writeInt32(channels, (int) input.size()));
        check(writer.finish());

        auto unit = depth == BitDepth::pcm16 ? 65536 : 256;
        auto expected = input;

        for (auto& sample: expected)
            sample = (sample >> (depth == BitDepth::pcm16 ? 16 : 8)) * unit;

        auto file = Opened(sink.takeData());
        check(file.ok);
        auto read = readAllInt32(file.reader);
        check(read[0] == expected);
        check(read[1] == std::vector<std::int32_t>(input.size(), 0));
    }
};

auto tNullChannel = test("Files/FlacWriter/aNullChannelWritesSilence") = []
{
    auto input = synthetic(2, 5000, 5);
    const float* both[] = {input[0].data(), input[1].data()};
    const float* onlyFirst[] = {input[0].data(), nullptr};

    auto sink = MemorySink();
    auto writer = FlacWriter();
    check(writer.open(sink, makeOptions(2, 48000.0, BitDepth::pcm24)));
    check(writer.write(both, 5000));
    check(writer.write(onlyFirst, 5000));
    check(writer.finish());

    auto expected = expectedAfter(BitDepth::pcm24, input);
    expected[0].insert(
        expected[0].end(), expected[0].begin(), expected[0].begin() + 5000);
    expected[1].resize(10000, 0.f);

    auto file = Opened(sink.takeData());
    check(file.ok);
    check(sameBits(readAll(file.reader), expected));
};

auto tLevels = test("Files/FlacWriter/everyCompressionLevelIsLossless") = []
{
    auto input = synthetic(2, 10007, 8);

    for (auto depth: {BitDepth::pcm16, BitDepth::pcm24})
        for (auto level = 0; level <= 8; ++level)
        {
            auto options = makeOptions(2, 48000.0, depth);
            options.compressionLevel = level;

            auto file = Opened(writeWithWriter<FlacWriter>(options, input));
            check(file.ok);
            check(sameBits(readAll(file.reader), expectedAfter(depth, input)));
        }
};

// --- Options and call errors --------------------------------------------------

auto tInvalidOptions = test("Files/FlacWriter/invalidOptionsWriteNothing") = []
{
    auto attempt = [](const FlacWriterOptions& options)
    {
        auto sink = MemorySink();
        auto writer = FlacWriter();
        auto opened = writer.open(sink, options);
        check(writer.isOpen() == opened);
        return opened || !sink.getData().empty();
    };

    auto base = makeOptions(2, 48000.0, BitDepth::pcm24);
    check(attempt(base));

    for (auto rate: {0.0,
                     0.5,
                     -44100.0,
                     1048576.0,
                     1e300,
                     std::numeric_limits<double>::quiet_NaN(),
                     std::numeric_limits<double>::infinity()})
    {
        auto o = base;
        o.sampleRate = rate;
        check(!attempt(o));
    }

    auto fractional = base;
    fractional.sampleRate = 1048575.5;
    check(attempt(fractional));

    for (auto channels: {-1, 0, 9})
    {
        auto o = base;
        o.numChannels = channels;
        check(!attempt(o));
    }

    for (auto depth:
         {BitDepth::pcm8, BitDepth::pcm32, BitDepth::float32, BitDepth::float64})
    {
        auto o = base;
        o.bitDepth = depth;
        check(!attempt(o));
    }

    for (auto level: {-1, 9})
    {
        auto o = base;
        o.compressionLevel = level;
        check(!attempt(o));
    }
};

auto tCallErrors = test("Files/FlacWriter/callsOutOfStateFail") = []
{
    auto options = makeOptions(1, 48000.0, BitDepth::pcm16);
    auto writer = FlacWriter();
    auto samples = std::vector<float> {0.0f};
    const float* channels[] = {samples.data()};

    check(!writer.isOpen());
    check(!writer.write(channels, 1));
    check(!writer.finish());

    auto sink = MemorySink();
    check(writer.open(sink, options));

    auto other = MemorySink();
    check(!writer.open(other, options));
    check(other.getData().empty());
    check(writer.isOpen());

    check(writer.write(channels, 0));
    check(!writer.write(channels, -1));
    check(!writer.write(nullptr, 1));
    check(!writer.writeInt32(nullptr, 1));
    check(writer.write(channels, 1));
    check(writer.framesWritten() == 1);
    check(writer.finish());
    check(writer.framesWritten() == 1);
    check(!writer.write(channels, 1));
    check(!writer.finish());
    check(StreamInfo(sink.getData()).numFrames == 1);

    // Re-opening after finish starts a new file.
    auto again = MemorySink();
    check(writer.open(again, options));
    check(writer.framesWritten() == 0);
    check(writer.finish());
};

auto tDestructorFinishes = test("Files/FlacWriter/destructorFinishesTheFile") = []
{
    auto sink = MemorySink();

    {
        auto writer = FlacWriter();
        check(writer.open(sink, makeOptions(1, 48000.0, BitDepth::pcm16)));
        auto samples = std::vector<float> {0.5f, 0.5f};
        const float* channels[] = {samples.data()};
        check(writer.write(channels, 2));
    }

    auto info = StreamInfo(sink.getData());
    check(info.numFrames == 2 && info.hasMd5);

    auto file = Opened(sink.takeData());
    check(file.ok);
    check(file.reader.numFrames() == 2);
};

// --- Sinks that fail ----------------------------------------------------------

auto tSinkFailure = test("Files/FlacWriter/aRefusingSinkFailsTheWriter") = []
{
    auto options = makeOptions(2, 48000.0, BitDepth::pcm16);
    auto input = synthetic(2, 20000, 9);
    auto pointers = pointersTo(input);

    // Refuses the header.
    {
        auto sink = TroubledSink(50);
        auto writer = FlacWriter();
        check(!writer.open(sink, options));
        check(!writer.isOpen());
        check(sink.getData().empty());
    }

    // Takes the header, refuses the samples.
    {
        auto sink = TroubledSink(noLimit);
        auto writer = FlacWriter();
        check(writer.open(sink, options));
        sink.limit = sink.position() + 100;
        check(!writer.write(pointers.data(), 20000));
        check(writer.framesWritten() == 0);

        sink.limit = noLimit;
        check(!writer.write(pointers.data(), 1));
        check(!writer.finish());
        check(!writer.isOpen());
        check(writer.framesWritten() == 0);

        auto info = StreamInfo(sink.getData());
        check(info.isFlac && info.numFrames == 0 && !info.hasMd5);
    }

    // Refuses only the last block, which finish() writes.
    {
        auto sink = TroubledSink(noLimit);
        auto writer = FlacWriter();
        check(writer.open(sink, options));
        check(writer.write(pointers.data(), 100));
        check(writer.framesWritten() == 100);
        sink.limit = sink.position();
        check(!writer.finish());
        check(!writer.isOpen());
        check(writer.framesWritten() == 0);
    }

    // Refuses the totals, which finish() writes over the header.
    {
        auto sink = TroubledSink(noLimit);
        sink.overwrites = false;
        auto writer = FlacWriter();
        check(writer.open(sink, options));
        check(writer.write(pointers.data(), 20000));
        check(!writer.finish());
        check(!writer.isOpen());
        check(writer.framesWritten() == 20000);
    }
};

auto tFramesWritten =
    test("Files/FlacWriter/framesWrittenAfterAFailureCountsWhatTheSinkTook") = []
{
    struct Case
    {
        int level;
        int blockFrames;
    };

    auto input = synthetic(2, 20000, 9);
    auto pointers = pointersTo(input);

    for (auto throws: {false, true})
        for (auto [level, blockFrames]: {Case {0, 1152}, Case {5, 4096}})
        {
            auto options = makeOptions(2, 48000.0, BitDepth::pcm16);
            options.compressionLevel = level;

            auto sink = TroubledSink(noLimit, throws);
            auto writer = FlacWriter();
            check(writer.open(sink, options));

            auto oneBlockAndABit = blockFrames + 1000;
            check(writer.write(pointers.data(), oneBlockAndABit));
            check(writer.framesWritten() == oneBlockAndABit);

            sink.limit = sink.position();
            auto wrote = false;
            auto threw = throwsSinkError(
                [&] { wrote = writer.write(pointers.data(), 20000); });
            check(threw == throws);
            check(!wrote);
            check(writer.framesWritten() == blockFrames);

            check(!writer.finish());
            check(writer.framesWritten() == blockFrames);
        }
};

auto tSeekFailure = test("Files/FlacWriter/anyFailedSeekFailsFinish") = []
{
    auto input = synthetic(2, 5000, 9);
    auto pointers = pointersTo(input);

    struct Case
    {
        int numFrames;
        int seeksInFinish;
    };

    // The last seek is the writer's own, back to the end of the file.
    for (auto [numFrames, seeksInFinish]: {Case {5000, 4}, Case {0, 5}})
        for (auto throws: {false, true})
            for (auto allowed = 0; allowed <= seeksInFinish; ++allowed)
            {
                auto sink = TroubledSink(noLimit, throws);
                auto writer = FlacWriter();
                check(writer.open(sink, makeOptions(2, 48000.0, BitDepth::pcm16)));
                check(writer.write(pointers.data(), numFrames));
                sink.seeksLeft = allowed;

                auto finished = false;
                auto threw = throwsSinkError([&] { finished = writer.finish(); });
                auto enough = allowed == seeksInFinish;
                check(finished == enough);
                check(threw == (throws && !enough));
                check(!writer.isOpen());
                check(!writer.finish());
                check(writer.framesWritten() == numFrames);

                if (allowed >= seeksInFinish - 1)
                    check(StreamInfo(sink.getData()).numFrames == numFrames);
            }
};

auto tThrowingSink = test("Files/FlacWriter/aThrowingSinkReachesTheCaller") = []
{
    auto options = makeOptions(2, 48000.0, BitDepth::pcm16);
    auto input = synthetic(2, 20000, 9);
    auto pointers = pointersTo(input);

    // At the header.
    {
        auto sink = TroubledSink(0, true);
        auto writer = FlacWriter();
        check(throwsSinkError([&] { writer.open(sink, options); }));
        check(!writer.isOpen());
    }

    // Mid-stream: the writer has failed, and the exception comes only once.
    {
        auto sink = TroubledSink(noLimit, true);
        auto writer = FlacWriter();
        check(writer.open(sink, options));
        sink.limit = sink.position() + 100;
        check(throwsSinkError([&] { writer.write(pointers.data(), 20000); }));
        check(writer.isOpen());
        check(!writer.write(pointers.data(), 1));
        check(!writer.finish());
        check(!writer.isOpen());
    }

    // In finish(): from the last block, then from the totals over the header.
    for (auto takesLastBlock: {false, true})
    {
        auto sink = TroubledSink(noLimit, true);
        auto writer = FlacWriter();
        check(writer.open(sink, options));
        check(writer.write(pointers.data(), 100));
        sink.overwrites = false;

        if (!takesLastBlock)
            sink.limit = sink.position();

        check(throwsSinkError([&] { writer.finish(); }));
        check(!writer.isOpen());
        check(!writer.finish());
        check(writer.framesWritten() == (takesLastBlock ? 100 : 0));
    }

    // The same two in the destructor, which swallows them.
    for (auto takesLastBlock: {false, true})
    {
        auto sink = TroubledSink(noLimit, true);
        auto writer = FlacWriter();
        check(writer.open(sink, options));
        check(writer.write(pointers.data(), 100));
        sink.overwrites = false;

        if (!takesLastBlock)
            sink.limit = sink.position();
    }
};

auto tNoAllocations =
    test("Files/FlacWriter/ourOwnCodeDoesNotAllocateWhileWriting") = []
{
    auto input = synthetic(2, 10000, 3);
    auto pointers = pointersTo(input);
    auto ints = std::vector<std::int32_t>(10000, 0x12345678);
    const std::int32_t* intPointers[] = {ints.data(), nullptr};

    for (auto depth: {BitDepth::pcm16, BitDepth::pcm24})
        for (auto channels: {1, 2})
        {
            auto sink = CountingSink();
            auto writer = FlacWriter();
            check(writer.open(sink, makeOptions(channels, 48000.0, depth)));

            auto ok = true;
            auto stats = allocationsIn(
                [&]
                {
                    ok = writer.write(pointers.data(), 10000) && ok;
                    ok = writer.writeInt32(intPointers, 10000) && ok;
                });

            check(ok);
            check(stats.count == 0);
            check(writer.finish());
        }
};
} // namespace FilesFlacWriterTests
