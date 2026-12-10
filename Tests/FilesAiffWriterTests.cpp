// Tests for Files::AiffWriter: the AIFF and AIFF-C layouts per depth and byte
// order, the 80-bit sample rate, round trips through AiffReader, the 32-bit size
// limit, finish() and its failure modes, the write path's allocations, and pinned
// files reproduced from their synthetic input.

#include "FilesTestHelpers.h"

#include <MakeASound/Files/AiffFormat.h>

#include <algorithm>
#include <limits>

namespace FilesAiffWriterTests
{
using namespace nano;
using namespace FilesTestHelpers;

using Files::AiffReader;
using Files::AiffWriter;
using Files::AiffWriterOptions;
using Files::BitDepth;
using Files::MemorySink;
using Files::MemorySource;

namespace
{
AiffWriterOptions
    makeOptions(int channels, double rate, BitDepth depth, bool littleEndian = false)
{
    auto options = AiffWriterOptions {};
    options.numChannels = channels;
    options.sampleRate = rate;
    options.bitDepth = depth;
    options.littleEndian = littleEndian;
    return options;
}

struct Opened
{
    explicit Opened(const Bytes& bytes)
        : source(Bytes(bytes))
    {
        ok = reader.open(source);
    }

    MemorySource source;
    AiffReader reader;
    bool ok = false;
};

Bytes fver()
{
    return aiffChunk("FVER", ByteWriter {}.u32be(0xA2805140u).bytes);
}

Rate rateBytes(double rate)
{
    return Files::Detail::doubleToExtended(rate);
}

// Keeps the first bytes it is given and only counts the rest, so a test can
// write a file far larger than memory and still read its header back. Never
// allocates after construction.
class HeaderKeepingSink : public Files::ByteSink
{
public:
    bool write(MakeASound::Span<const std::uint8_t> bytes) override
    {
        auto size = (std::int64_t) bytes.getSize();

        for (auto i = std::int64_t {0};
             i < size && writePosition + i < (std::int64_t) kept.size();
             ++i)
            kept[(std::size_t) (writePosition + i)] = bytes[(std::size_t) i];

        writePosition += size;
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

    Bytes kept = Bytes(256);
    std::int64_t writePosition = 0;
    std::int64_t extent = 0;
};

// A sink that refuses every write after the first 'limit' bytes.
class FailingSink : public MemorySink
{
public:
    explicit FailingSink(std::size_t limitToUse)
        : limit(limitToUse)
    {
    }

    bool write(MakeASound::Span<const std::uint8_t> bytes) override
    {
        if ((std::size_t) position() + bytes.getSize() > limit)
            return false;

        return MemorySink::write(bytes);
    }

    std::size_t limit;
};

std::uint32_t readU32BE(const Bytes& bytes, std::size_t offset)
{
    return MakeASound::ByteOrder::loadU32BE(bytes.data() + offset);
}

// --- Layouts ------------------------------------------------------------------

// 1, -1, 0, 0.5 and -0.5 as full-scale int32 words.
const auto boundaryInput = std::vector<float> {1.0f, -1.0f, 0.0f, 0.5f, -0.5f};
const auto boundaryWords = std::vector<std::uint32_t> {
    0x7fffffffu, 0x80000000u, 0u, 0x40000000u, 0xc0000000u};

struct Layout
{
    const char* label;
    BitDepth depth;
    bool littleEndian;
    int bits;
    const char* compression; // empty for a plain AIFF file
    const char* name;
};

constexpr Layout layouts[] = {
    {"aiff-8", BitDepth::pcm8, false, 8, "", ""},
    {"aiff-16", BitDepth::pcm16, false, 16, "", ""},
    {"aiff-24", BitDepth::pcm24, false, 24, "", ""},
    {"aiff-32", BitDepth::pcm32, false, 32, "", ""},
    {"sowt-16", BitDepth::pcm16, true, 16, "sowt", "little endian"},
    {"fl32", BitDepth::float32, false, 32, "fl32", "32-bit floating point"},
    {"fl64", BitDepth::float64, false, 64, "fl64", "64-bit floating point"},
};

// The samples a layout stores for boundaryInput, written independently of the
// writer: the top bits of each full-scale word in the layout's byte order, or the
// floats big-endian.
Bytes boundarySamples(const Layout& layout)
{
    auto out = ByteWriter {};

    for (std::size_t i = 0; i < boundaryInput.size(); ++i)
    {
        auto word = boundaryWords[i];

        if (layout.depth == BitDepth::float32)
            out.f32be(boundaryInput[i]);
        else if (layout.depth == BitDepth::float64)
            out.f64be((double) boundaryInput[i]);
        else if (layout.littleEndian)
            out.le(word >> (32 - layout.bits), layout.bits / 8);
        else
            out.be(word >> (32 - layout.bits), layout.bits / 8);
    }

    return out.bytes;
}

Bytes expectedFile(const Layout& layout,
                   int channels,
                   std::uint32_t frames,
                   const Rate& rate,
                   const Bytes& samples)
{
    if (std::string_view(layout.compression).empty())
        return aiffFile("AIFF",
                        {comm(channels, frames, layout.bits, rate), ssnd(samples)});

    return aiffFile(
        "AIFC",
        {fver(),
         comm(channels, frames, layout.bits, rate, layout.compression, layout.name),
         ssnd(samples)});
}

auto tLayouts = test("Files/AiffWriter/fileBytesPerDepthAndByteOrder") = []
{
    for (auto& layout: layouts)
    {
        auto file =
            writeToMemory(makeOptions(1, 44100.0, layout.depth, layout.littleEndian),
                          Channels {boundaryInput});
        auto expected =
            expectedFile(layout, 1, 5, rate44100, boundarySamples(layout));
        check(file == expected, layout.label);
    }
};

auto tHeaderSizes = test("Files/AiffWriter/headerSizesAndPadding") = []
{
    // Plain AIFF: 12 + COMM (8 + 18) + SSND header (16); five 8-bit samples are
    // padded to six, counted in FORM but not in SSND.
    auto plain = writeToMemory(makeOptions(1, 48000.0, BitDepth::pcm8),
                               Channels {{0.f, 0.f, 0.f, 0.f, 0.f}});
    check(plain.size() == 54 + 6);
    check(textAt(plain, 0, 4) == "FORM" && readU32BE(plain, 4) == 52);
    check(textAt(plain, 8, 4) == "AIFF" && textAt(plain, 12, 4) == "COMM");
    check(readU32BE(plain, 16) == 18);
    check(textAt(plain, 38, 4) == "SSND" && readU32BE(plain, 42) == 13);
    check(plain.back() == 0);

    // AIFF-C float: 12 + FVER (12) + COMM (8 + 44) + SSND header (16).
    auto aifc = writeToMemory(makeOptions(2, 48000.0, BitDepth::float32),
                              Channels {{0.25f}, {-0.25f}});
    check(aifc.size() == 92 + 8);
    check(readU32BE(aifc, 4) == 92);
    check(textAt(aifc, 8, 4) == "AIFC" && textAt(aifc, 12, 4) == "FVER");
    check(readU32BE(aifc, 16) == 4 && readU32BE(aifc, 20) == 0xA2805140u);
    check(textAt(aifc, 24, 4) == "COMM" && readU32BE(aifc, 28) == 44);
    check(textAt(aifc, 50, 4) == "fl32");
    check(textAt(aifc, 76, 4) == "SSND" && readU32BE(aifc, 80) == 16);

    // 'sowt': the name "little endian" (13 + 1 bytes, even, no pad).
    auto sowt = writeToMemory(makeOptions(1, 48000.0, BitDepth::pcm16, true),
                              Channels {{0.5f}});
    check(sowt.size() == 84 + 2);
    check(readU32BE(sowt, 28) == 36 && textAt(sowt, 50, 4) == "sowt");
    check(sowt[54] == 13 && textAt(sowt, 55, 13) == "little endian");
    check(textAt(sowt, 68, 4) == "SSND");
    check(sowt[84] == 0x00 && sowt[85] == 0x40);
};

auto tProvisionalHeader = test("Files/AiffWriter/openWritesAValidEmptyFile") = []
{
    for (auto& layout: layouts)
    {
        auto sink = MemorySink();
        auto writer = AiffWriter();
        check(writer.open(
            sink, makeOptions(3, 22050.0, layout.depth, layout.littleEndian)));
        check(writer.isOpen());

        auto expected = expectedFile(layout, 3, 0, rateBytes(22050.0), {});
        check(sink.getData() == expected, layout.label);

        auto file = Opened(sink.getData());
        check(file.ok && file.reader.numFrames() == 0);
        check(file.reader.numChannels() == 3);
        check(writer.finish());
        check(sink.getData() == expected, layout.label);
    }
};

auto tInterleaving =
    test("Files/AiffWriter/framesInterleaveAndNullChannelsAreSilent") = []
{
    auto sink = MemorySink();
    auto writer = AiffWriter();
    check(writer.open(sink, makeOptions(3, 44100.0, BitDepth::pcm16)));

    auto left = std::vector<float> {0.5f, -0.5f};
    auto right = std::vector<float> {0.25f, -0.25f};
    const float* channels[] = {left.data(), nullptr, right.data()};
    check(writer.write(channels, 2));
    check(writer.finish());

    auto samples = ByteWriter {};
    samples.u16be(0x4000).u16be(0).u16be(0x2000);
    samples.u16be(0xc000).u16be(0).u16be(0xe000);
    check(sink.getData()
          == aiffFile("AIFF", {comm(3, 2, 16, rate44100), ssnd(samples.bytes)}));
};

auto tInt32Encoding = test("Files/AiffWriter/writeInt32ShiftsToTheDepth") = []
{
    auto values =
        std::vector<std::int32_t> {0x12345678, -0x12345678, 0x7fffffff, -1, 0};
    const std::int32_t* channels[] = {values.data()};

    for (auto& layout: layouts)
    {
        auto sink = MemorySink();
        auto writer = AiffWriter();
        check(writer.open(
            sink, makeOptions(1, 44100.0, layout.depth, layout.littleEndian)));
        check(writer.writeInt32(channels, (int) values.size()));
        check(writer.finish());

        auto samples = ByteWriter {};

        for (auto v: values)
        {
            auto word = (std::uint32_t) v;

            if (layout.depth == BitDepth::float32)
                samples.f32be(Files::int32ToFloat(v));
            else if (layout.depth == BitDepth::float64)
                samples.f64be((double) v / 2147483648.0);
            else if (layout.littleEndian)
                samples.le(word >> (32 - layout.bits), layout.bits / 8);
            else
                samples.be(word >> (32 - layout.bits), layout.bits / 8);
        }

        check(sink.getData() == expectedFile(layout, 1, 5, rate44100, samples.bytes),
              layout.label);
    }
};

// --- The 80-bit sample rate ---------------------------------------------------

auto tExtendedBytes = test("Files/AiffWriter/sampleRateAsExtendedBytes") = []
{
    struct Case
    {
        double rate;
        Rate bytes;
    };

    for (auto c: {Case {44100.0, rate44100},
                  Case {48000.0, rate48000},
                  Case {96000.0, {0x40, 0x0f, 0xbb, 0x80, 0, 0, 0, 0, 0, 0}},
                  Case {22050.0, {0x40, 0x0d, 0xac, 0x44, 0, 0, 0, 0, 0, 0}},
                  Case {8000.0, {0x40, 0x0b, 0xfa, 0x00, 0, 0, 0, 0, 0, 0}},
                  Case {44100.5, {0x40, 0x0e, 0xac, 0x44, 0x80, 0, 0, 0, 0, 0}},
                  Case {1.0, {0x3f, 0xff, 0x80, 0, 0, 0, 0, 0, 0, 0}},
                  Case {0.5, {0x3f, 0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0}},
                  Case {0.0, {}},
                  Case {-44100.0, {0xc0, 0x0e, 0xac, 0x44, 0, 0, 0, 0, 0, 0}}})
    {
        check(rateBytes(c.rate) == c.bytes);
    }

    // A double's whole mantissa lands in the extended one's top 53 bits.
    auto third = rateBytes(48000.0 / 3.0 + 1.0 / 3.0);
    auto mantissa = std::uint64_t {0};

    for (auto i = 2; i < 10; ++i)
        mantissa = (mantissa << 8) | third[(std::size_t) i];

    check((mantissa & 0x7ff) == 0);
    check((mantissa >> 63) == 1);

    auto file =
        writeToMemory(makeOptions(1, 44100.5, BitDepth::pcm16), Channels {{0.f}});
    auto stored = rateBytes(44100.5);
    check(slice(file, 28, 10) == Bytes(stored.begin(), stored.end()));
};

auto tRateRoundTrip = test("Files/AiffWriter/sampleRatesReadBackExactly") = []
{
    for (auto rate: {44100.0,
                     48000.0,
                     96000.0,
                     44100.5,
                     11025.0,
                     352800.0,
                     48000.0 / 7.0,
                     8000.123456789,
                     0.001,
                     1e-300,
                     1e300,
                     4294967296.5,
                     std::numeric_limits<double>::denorm_min(),
                     std::numeric_limits<double>::max()})
    {
        auto file = Opened(
            writeToMemory(makeOptions(1, rate, BitDepth::pcm16), Channels {{0.f}}));
        check(file.ok);
        check(file.reader.sampleRate() == rate);
    }
};

// --- Round trips through AiffReader --------------------------------------------

float expectedAfter(BitDepth depth, float x)
{
    auto v = Files::floatToInt32(x);

    switch (depth)
    {
        case BitDepth::pcm8:
            return Files::int32ToFloat((v >> 24) * 16777216);
        case BitDepth::pcm16:
            return Files::int32ToFloat((v >> 16) * 65536);
        case BitDepth::pcm24:
            return Files::int32ToFloat((v >> 8) * 256);
        case BitDepth::pcm32:
            return Files::int32ToFloat(v);
        case BitDepth::float32:
        case BitDepth::float64:
            return x;
    }

    return x;
}

auto tRoundTrips =
    test("Files/AiffWriter/writerToReaderPerLayoutAndChannelCount") = []
{
    for (auto& layout: layouts)
    {
        for (auto channels: {1, 2, 3, 6})
        {
            auto input = synthetic(channels, 101, (std::uint32_t) channels + 20);
            auto file = Opened(writeToMemory(
                makeOptions(channels, 88200.0, layout.depth, layout.littleEndian),
                input));
            check(file.ok, layout.label);
            check(file.reader.numChannels() == channels);
            check(file.reader.numFrames() == 101);
            check(file.reader.sampleRate() == 88200.0);
            check(file.reader.bitDepth() == layout.bits);
            check(file.reader.isFloat()
                  == (layout.depth == BitDepth::float32
                      || layout.depth == BitDepth::float64));

            auto expected = input;

            for (auto& channel: expected)
                for (auto& x: channel)
                    x = expectedAfter(layout.depth, x);

            check(sameBits(readAll(file.reader), expected), layout.label);
        }
    }
};

auto tInt32RoundTrips = test("Files/AiffWriter/int32WriterToReaderMatchesWav") = []
{
    auto lcg = Lcg(7);
    auto values =
        std::vector<std::vector<std::int32_t>>(2, std::vector<std::int32_t>(257));

    for (auto& channel: values)
        for (auto& v: channel)
            v = (std::int32_t) lcg.next();

    values[0][0] = std::numeric_limits<std::int32_t>::min();
    values[0][1] = std::numeric_limits<std::int32_t>::max();
    const std::int32_t* pointers[] = {values[0].data(), values[1].data()};

    for (auto& layout: layouts)
    {
        auto aiffSink = MemorySink();
        auto aiff = AiffWriter();
        check(aiff.open(aiffSink,
                        makeOptions(2, 44100.0, layout.depth, layout.littleEndian)));
        check(aiff.writeInt32(pointers, 257));
        check(aiff.finish());

        // The same samples through the WAV writer and reader decode identically.
        auto wavOptions = Files::WavWriterOptions {};
        wavOptions.numChannels = 2;
        wavOptions.bitDepth = layout.depth;
        auto wavSink = MemorySink();
        auto wav = Files::WavWriter();
        check(wav.open(wavSink, wavOptions));
        check(wav.writeInt32(pointers, 257));
        check(wav.finish());

        auto aiffFileRead = Opened(aiffSink.getData());
        auto wavSource = MemorySource(Bytes(wavSink.getData()));
        auto wavReader = Files::WavReader();
        check(aiffFileRead.ok && wavReader.open(wavSource));

        auto fromAiff = readAllInt32(aiffFileRead.reader);
        check(fromAiff == readAllInt32(wavReader), layout.label);

        if (layout.depth != BitDepth::float32 && layout.depth != BitDepth::float64)
        {
            auto shift = 32 - layout.bits;

            for (std::size_t c = 0; c < 2; ++c)
            {
                for (std::size_t i = 0; i < 257; ++i)
                {
                    auto kept = ((std::uint32_t) values[c][i] >> shift) << shift;
                    check(fromAiff[c][i] == (std::int32_t) kept, layout.label);
                }
            }
        }
    }
};

// Writes 'channels' through one open writer in calls of the given sizes, then the
// rest in a last call, and returns the file (empty if any step failed).
template <typename Writer, typename Options>
Bytes writeInChunks(const Options& options,
                    const Channels& channels,
                    const std::vector<int>& chunkSizes)
{
    auto sink = MemorySink();
    auto writer = Writer();

    if (!writer.open(sink, options))
        return {};

    auto numFrames = (int) channels[0].size();
    auto pointers = std::vector<const float*>(channels.size());
    auto ok = true;
    auto start = 0;
    auto sizes = chunkSizes;
    sizes.push_back(numFrames);

    for (auto size: sizes)
    {
        auto count = std::min(size, numFrames - start);

        for (std::size_t c = 0; c < channels.size(); ++c)
            pointers[c] = channels[c].data() + start;

        ok = writer.write(pointers.data(), count) && ok;
        start += count;
    }

    ok = writer.finish() && ok;
    return ok ? sink.takeData() : Bytes();
}

Channels readAiff(const Bytes& bytes, int channels, int frames, const char* label)
{
    auto file = Opened(bytes);
    check(file.ok, label);
    check(file.reader.numChannels() == channels, label);
    check(file.reader.numFrames() == frames, label);
    return file.ok ? readAll(file.reader) : Channels();
}

Channels readWav(const Bytes& bytes, int channels, int frames, const char* label)
{
    auto source = MemorySource(Bytes(bytes));
    auto reader = Files::WavReader();
    auto ok = reader.open(source);
    check(ok, label);
    check(reader.numChannels() == channels, label);
    check(reader.numFrames() == frames, label);
    return ok ? readAll(reader) : Channels();
}

// The writers encode in blocks of a 64 KiB scratch (Detail::makeWriteScratch):
// 65536 frames for one channel at 8 bits, 1365 for six at 64. 140000 frames make
// three blocks even there, and the chunked calls split blocks across calls.
auto tFloatRoundTrips = test("Files/AiffWriter/floatWriterToReaderMatchesWav") = []
{
    constexpr auto longFrames = 140000;
    const auto chunkSizes = std::vector<int> {1, 4099, 65537};

    for (auto& layout: layouts)
    {
        for (auto seed: {11u, 503u, 90001u})
        {
            for (auto channels: {1, 2, 6})
            {
                for (auto frames: {37, longFrames})
                {
                    auto input = synthetic(channels, frames, seed);
                    auto aiffOptions = makeOptions(
                        channels, 48000.0, layout.depth, layout.littleEndian);
                    auto wavOptions = Files::WavWriterOptions {};
                    wavOptions.numChannels = channels;
                    wavOptions.sampleRate = 48000.0;
                    wavOptions.bitDepth = layout.depth;

                    auto fromAiff = readAiff(writeToMemory(aiffOptions, input),
                                             channels,
                                             frames,
                                             layout.label);
                    auto fromWav = readWav(writeToMemory(wavOptions, input),
                                           channels,
                                           frames,
                                           layout.label);
                    check(sameBits(fromAiff, fromWav), layout.label);

                    if (frames != longFrames)
                        continue;

                    auto aiffChunked = readAiff(
                        writeInChunks<AiffWriter>(aiffOptions, input, chunkSizes),
                        channels,
                        frames,
                        layout.label);
                    auto wavChunked = readWav(
                        writeInChunks<Files::WavWriter>(
                            wavOptions, input, chunkSizes),
                        channels,
                        frames,
                        layout.label);
                    check(sameBits(aiffChunked, fromAiff), layout.label);
                    check(sameBits(wavChunked, fromWav), layout.label);
                }
            }
        }
    }
};

// --- Limits, options and call errors --------------------------------------------

auto tRefusesHugeWrite = test("Files/AiffWriter/refusesAWritePastTheSizeLimit") = []
{
    auto sink = HeaderKeepingSink();
    auto writer = AiffWriter();
    check(writer.open(sink, makeOptions(16, 48000.0, BitDepth::float64)));

    // 2^25 frames of 128 bytes: 4 GB, past FORM's 32 bits before anything is
    // written.
    const float* silent[16] = {};
    check(!writer.write(silent, 1 << 25));
    check(writer.isOpen() && writer.framesWritten() == 0);
    check(sink.extent == 92);

    check(writer.write(silent, 1));
    check(writer.finish());
    check(sink.extent == 92 + 128);
    check(readU32BE(sink.kept, 4) == 84 + 128);
};

auto tSizeLimitBoundary = test("Files/AiffWriter/writesUpToTheSizeLimitExactly") = []
{
    // Stereo float64 AIFF-C: a 92-byte header, so FORM = 84 + data, at most
    // 0xffffffff: 268435450 frames of 16 bytes fit, one more does not.
    constexpr auto maxFrames = 268435450;

    auto sink = HeaderKeepingSink();
    auto writer = AiffWriter();
    check(writer.open(sink, makeOptions(2, 48000.0, BitDepth::float64)));

    const float* silent[2] = {};
    check(writer.write(silent, maxFrames));
    check(!writer.write(silent, 1));
    check(writer.framesWritten() == maxFrames);
    check(writer.finish());

    auto& h = sink.kept;
    check(sink.extent == 92 + (std::int64_t) maxFrames * 16);
    check(sink.position() == sink.extent);
    check(readU32BE(h, 4) == 0xfffffff4u);
    check(readU32BE(h, 34) == (std::uint32_t) maxFrames);
    check(readU32BE(h, 80) == 0xffffffa8u);
};

auto tInvalidOptions = test("Files/AiffWriter/invalidOptionsWriteNothing") = []
{
    auto attempt = [](AiffWriterOptions options)
    {
        auto sink = MemorySink();
        auto writer = AiffWriter();
        auto opened = writer.open(sink, options);
        check(!writer.isOpen() || opened);
        return opened || !sink.getData().empty();
    };

    auto base = makeOptions(2, 48000.0, BitDepth::pcm24);
    check(attempt(base));

    auto o = base;
    o.sampleRate = 0.0;
    check(!attempt(o));
    o.sampleRate = -44100.0;
    check(!attempt(o));
    o.sampleRate = std::numeric_limits<double>::quiet_NaN();
    check(!attempt(o));
    o.sampleRate = std::numeric_limits<double>::infinity();
    check(!attempt(o));
    o.sampleRate = 0.5;
    check(attempt(o));
    o.sampleRate = 1e12;
    check(attempt(o));

    o = base;
    o.numChannels = 0;
    check(!attempt(o));
    o.numChannels = -1;
    check(!attempt(o));
    o.numChannels = 32768;
    check(!attempt(o));
    o.numChannels = 32767;
    check(attempt(o));

    o = base;
    o.bitDepth = (BitDepth) 99;
    check(!attempt(o));

    // Little-endian samples ('sowt') are 16-bit only.
    for (auto depth: {BitDepth::pcm8,
                      BitDepth::pcm24,
                      BitDepth::pcm32,
                      BitDepth::float32,
                      BitDepth::float64})
    {
        o = makeOptions(2, 48000.0, depth, true);
        check(!attempt(o));
        o.littleEndian = false;
        check(attempt(o));
    }

    check(attempt(makeOptions(2, 48000.0, BitDepth::pcm16, true)));
};

auto tCallErrors = test("Files/AiffWriter/callsOutOfStateFail") = []
{
    auto writer = AiffWriter();
    auto samples = std::vector<float> {0.0f};
    const float* channels[] = {samples.data()};

    check(!writer.isOpen());
    check(!writer.write(channels, 1));
    check(!writer.finish());

    auto sink = MemorySink();
    check(writer.open(sink, makeOptions(1, 48000.0, BitDepth::pcm16)));

    auto other = MemorySink();
    check(!writer.open(other, makeOptions(1, 48000.0, BitDepth::pcm16)));
    check(other.getData().empty());

    check(writer.write(channels, 0));
    check(!writer.write(channels, -1));
    check(!writer.write(nullptr, 1));
    check(writer.write(channels, 1));
    check(writer.framesWritten() == 1);
    check(writer.finish());
    check(writer.framesWritten() == 1);
    check(!writer.write(channels, 1));
    check(!writer.finish());

    // Re-opening after finish starts a new file.
    auto again = MemorySink();
    check(writer.open(again, makeOptions(1, 48000.0, BitDepth::pcm16)));
    check(writer.framesWritten() == 0);
    check(writer.finish());
};

auto tDestructorFinishes = test("Files/AiffWriter/destructorFinishesTheFile") = []
{
    auto sink = MemorySink();

    {
        auto writer = AiffWriter();
        check(writer.open(sink, makeOptions(1, 48000.0, BitDepth::pcm24)));
        auto samples = std::vector<float> {0.5f};
        const float* channels[] = {samples.data()};
        check(writer.write(channels, 1));
    }

    auto& file = sink.getData();
    check(file.size() == 54 + 4);
    check(readU32BE(file, 4) == 50);
    check(readU32BE(file, 22) == 1);
    check(readU32BE(file, 42) == 11);

    auto opened = Opened(file);
    check(opened.ok && opened.reader.numFrames() == 1);
};

auto tHeaderOffset = test("Files/AiffWriter/headerStartsAtTheSinkPosition") = []
{
    auto sink = MemorySink();
    auto prefix = Bytes {9, 9, 9, 9, 9};
    check(sink.write(prefix));

    auto writer = AiffWriter();
    check(writer.open(sink, makeOptions(1, 48000.0, BitDepth::pcm16)));
    auto samples = std::vector<float> {0.5f};
    const float* channels[] = {samples.data()};
    check(writer.write(channels, 1));
    check(writer.finish());

    auto& file = sink.getData();
    check(file.size() == 5 + 56);
    check(slice(file, 0, 5) == prefix);
    check(textAt(file, 5, 4) == "FORM" && readU32BE(file, 9) == 48);
    check(readU32BE(file, 5 + 22) == 1);
    check(textAt(file, 5 + 38, 4) == "SSND" && readU32BE(file, 5 + 42) == 10);
    check(sink.position() == (std::int64_t) file.size());
};

auto tSinkFailure = test("Files/AiffWriter/aRefusingSinkFailsTheWriter") = []
{
    // Refuses the header.
    {
        auto sink = FailingSink(40);
        auto writer = AiffWriter();
        check(!writer.open(sink, makeOptions(1, 48000.0, BitDepth::pcm16)));
        check(!writer.isOpen());
    }

    // Takes the header, refuses the samples.
    {
        auto sink = FailingSink(60);
        auto writer = AiffWriter();
        check(writer.open(sink, makeOptions(1, 48000.0, BitDepth::pcm16)));

        auto samples = std::vector<float>(100, 0.0f);
        const float* channels[] = {samples.data()};
        check(!writer.write(channels, 100));
        check(!writer.write(channels, 1));
        check(!writer.finish());
        check(!writer.isOpen());
    }
};

auto tNoAllocations = test("Files/AiffWriter/writingNeverAllocates") = []
{
    auto input = synthetic(2, 5000, 3);
    auto pointers = pointersTo(input);
    auto ints = std::vector<std::int32_t>(5000, 0x12345678);
    const std::int32_t* intPointers[] = {ints.data(), nullptr};

    for (auto& layout: layouts)
    {
        auto sink = HeaderKeepingSink();
        auto writer = AiffWriter();
        check(writer.open(
            sink, makeOptions(2, 48000.0, layout.depth, layout.littleEndian)));

        auto ok = true;
        auto stats = allocationsIn(
            [&]
            {
                ok = writer.write(pointers.data(), 5000) && ok;
                ok = writer.writeInt32(intPointers, 5000) && ok;
            });

        check(ok);
        check(stats.count == 0, layout.label);
        check(writer.finish());
    }
};

// --- The pinned files ---------------------------------------------------------

struct Golden
{
    const char* name;
    int channels, frames;
    std::uint32_t seed;
    double rate;
    BitDepth depth;
    bool littleEndian;
    std::size_t size;
    std::uint64_t hash;
};

constexpr Golden goldens[] = {
    {"aiff-mono-8",
     1,
     47,
     2,
     48000,
     BitDepth::pcm8,
     false,
     102,
     0x70ee1c63b7b48ee1ull},
    {"aiff-mono-16",
     1,
     48,
     2,
     48000,
     BitDepth::pcm16,
     false,
     150,
     0x8b2a838513be6064ull},
    {"aiff-mono-24",
     1,
     47,
     2,
     44100,
     BitDepth::pcm24,
     false,
     196,
     0xef3de38498ebdc92ull},
    {"aiff-stereo-32",
     2,
     64,
     1,
     96000,
     BitDepth::pcm32,
     false,
     566,
     0xdac9d360280ed646ull},
    {"aiff-stereo-24-fractional-rate",
     2,
     63,
     1,
     44100.5,
     BitDepth::pcm24,
     false,
     432,
     0xb1b54f7c6cf7c3d1ull},
    {"aifc-sowt-stereo-16",
     2,
     64,
     1,
     48000,
     BitDepth::pcm16,
     true,
     340,
     0x34994ed74f0afc50ull},
    {"aifc-fl32-stereo",
     2,
     64,
     1,
     48000,
     BitDepth::float32,
     false,
     604,
     0x45cca0161c5610b7ull},
    {"aifc-fl64-mono",
     1,
     48,
     2,
     22050,
     BitDepth::float64,
     false,
     476,
     0x09a5ea7a1daa7d9dull},
};

std::string hexOf(std::uint64_t value)
{
    constexpr auto digits = "0123456789abcdef";
    auto out = std::string("0x");

    for (auto shift = 60; shift >= 0; shift -= 4)
        out.push_back(digits[(value >> shift) & 0xf]);

    return out;
}

auto tGoldens = test("Files/AiffGolden/pinnedFilesFromSyntheticInput") = []
{
    for (auto& g: goldens)
    {
        auto file =
            writeToMemory(makeOptions(g.channels, g.rate, g.depth, g.littleEndian),
                          synthetic(g.channels, g.frames, g.seed));
        auto hash = fnv1a64(file);
        check(file.size() == g.size,
              std::string(g.name) + " size " + std::to_string(file.size()));
        check(hash == g.hash, std::string(g.name) + " hash " + hexOf(hash));
    }
};
} // namespace
} // namespace FilesAiffWriterTests
