// readFrames and writeFrames against a conversion of one sample at a time, for the
// encodings that convert in blocks.

#include "FilesTestHelpers.h"

#include <MakeASound/Files/ConversionRules.h>
#include <MakeASound/Files/FrameReading.h>
#include <MakeASound/Files/FrameWriting.h>

#include <algorithm>

namespace FilesFrameConversionTests
{
using namespace nano;
using namespace FilesTestHelpers;

using Files::MemorySink;
using Files::MemorySource;
using Files::Detail::bytesPerSample;
using Files::Detail::Encoding;
using MakeASound::Span;

namespace
{
constexpr auto untouched = -123.0f;
constexpr auto guardSamples = 16;

struct Case
{
    Encoding encoding = Encoding::int16LE;
    int numChannels = 1;
    int numFrames = 0;
    int byteOffset = 0;
    int scratchFrames = 1;
    std::uint32_t nullChannels = 0;

    int frameBytes() const { return numChannels * bytesPerSample(encoding); }

    bool isNull(int channel) const
    {
        return channel < 32 && ((nullChannels >> channel) & 1) != 0;
    }

    std::string describe() const
    {
        return "encoding " + std::to_string((int) encoding) + ", channels "
               + std::to_string(numChannels) + ", frames "
               + std::to_string(numFrames) + ", offset " + std::to_string(byteOffset)
               + ", scratch " + std::to_string(scratchFrames) + ", null "
               + std::to_string(nullChannels);
    }
};

template <typename Function>
void forEachCase(Function&& function)
{
    constexpr auto floatBlockSize = Files::Detail::floatBlockSize;

    for (auto encoding: {Encoding::int16LE,
                         Encoding::int16BE,
                         Encoding::int24LE,
                         Encoding::int24BE,
                         Encoding::int32LE,
                         Encoding::int32BE,
                         Encoding::float32LE})
    {
        for (auto numChannels: {1, 2, 3, 6, 8})
        {
            auto block = floatBlockSize / numChannels;
            auto all = (1u << numChannels) - 1;

            for (auto numFrames:
                 {0, 1, 7, 64, block - 1, block, block + 1, 2 * block + 3})
                for (auto scratchFrames: {numFrames + 1, block + 2})
                    for (auto byteOffset: {0, 1, 2, 3})
                        for (auto nulls: {0u, 1u, 1u << (numChannels - 1), all})
                            function(Case {encoding,
                                           numChannels,
                                           numFrames,
                                           byteOffset,
                                           scratchFrames,
                                           nulls});
        }

        for (auto numChannels: {floatBlockSize, floatBlockSize + 1})
            for (auto nulls: {0u, 1u})
                function(Case {encoding, numChannels, 5, 1, 2, nulls});
    }
}

std::uint32_t nextRandom(std::uint32_t& state)
{
    state = state * 1664525u + 1013904223u;
    return state ^ (state >> 16);
}

std::vector<float> awkwardSamples(int count, std::uint32_t seed)
{
    constexpr auto quietNaNWithPayload = 0x7fc12345u;
    constexpr auto signallingNaN = 0x7f812345u;
    constexpr auto negativeNaN = 0xffc00001u;
    constexpr auto smallestDenormal = 0x00000001u;
    constexpr auto largestNegativeDenormal = 0x807fffffu;
    constexpr auto infinity = std::numeric_limits<float>::infinity();

    const auto special = std::array {std::bit_cast<float>(quietNaNWithPayload),
                                     std::bit_cast<float>(signallingNaN),
                                     std::bit_cast<float>(negativeNaN),
                                     std::bit_cast<float>(smallestDenormal),
                                     std::bit_cast<float>(largestNegativeDenormal),
                                     infinity,
                                     -infinity,
                                     0.0f,
                                     -0.0f,
                                     1.0f,
                                     -1.0f,
                                     1.5f,
                                     -1.5f,
                                     3.0e9f,
                                     std::nextafter(1.0f, 0.0f),
                                     std::nextafter(-1.0f, 0.0f),
                                     0.5f,
                                     -0.5f,
                                     1.0f / 32768.0f,
                                     -1.0f / 32768.0f,
                                     -1.0e-10f};

    auto samples = std::vector<float>((std::size_t) count);

    for (auto& sample: samples)
    {
        auto random = nextRandom(seed);

        if (random % 4 == 0)
            sample = special[(random >> 8) % special.size()];
        else
            sample = (float) ((double) (std::int32_t) random / 2147483648.0);
    }

    return samples;
}

Channels awkwardChannels(const Case& c)
{
    auto channels = Channels {};

    for (auto channel = 0; channel < c.numChannels; ++channel)
        channels.push_back(awkwardSamples(c.numFrames, 17u + (unsigned) channel));

    return channels;
}

void writeTopBytes(ByteWriter& out, Encoding encoding, std::uint32_t word)
{
    auto width = bytesPerSample(encoding);
    auto top = word >> (8 * (4 - width));

    if (Files::Detail::isLittleEndian(encoding))
        out.le(top, width);
    else
        out.be(top, width);
}

void encodeOne(ByteWriter& out, Encoding encoding, float sample)
{
    if (encoding == Encoding::float32LE)
        out.f32(sample);
    else
        writeTopBytes(out,
                      encoding,
                      (std::uint32_t) Files::Detail::toFullScale((double) sample));
}

float decodeOne(const std::uint8_t* in, Encoding encoding)
{
    if (encoding == Encoding::float32LE)
        return std::bit_cast<float>(MakeASound::ByteOrder::loadU32LE(in));

    auto width = bytesPerSample(encoding);
    auto word = std::uint32_t {};

    for (auto i = 0; i < width; ++i)
    {
        auto significance =
            Files::Detail::isLittleEndian(encoding) ? i : width - 1 - i;
        word |= (std::uint32_t) in[i] << (8 * (4 - width + significance));
    }

    return Files::Detail::fromFullScale((std::int32_t) word);
}

Bytes encodeOneByOne(const Case& c, const Channels& channels)
{
    auto out = ByteWriter {};

    for (auto frame = 0; frame < c.numFrames; ++frame)
        for (auto channel = 0; channel < c.numChannels; ++channel)
            if (c.isNull(channel))
                out.zeros(bytesPerSample(c.encoding));
            else
                encodeOne(out,
                          c.encoding,
                          channels[(std::size_t) channel][(std::size_t) frame]);

    return std::move(out.bytes);
}

Bytes awkwardBytes(const Case& c)
{
    constexpr auto min = std::numeric_limits<std::int32_t>::min();
    constexpr auto max = std::numeric_limits<std::int32_t>::max();
    constexpr auto tieToEvenBelow = (1 << 24) + 1;
    constexpr auto tieToEvenAbove = (1 << 24) + 3;
    constexpr auto largeTieBelow = (1 << 30) + 64;
    constexpr auto largeTieAbove = (1 << 30) + 192;
    constexpr auto tieToFullScale = max - 63;

    constexpr auto special = std::array {0,
                                         1,
                                         -1,
                                         min,
                                         min + 1,
                                         min + 64,
                                         max,
                                         tieToEvenBelow,
                                         -tieToEvenBelow,
                                         tieToEvenAbove,
                                         -tieToEvenAbove,
                                         largeTieBelow,
                                         largeTieBelow - 1,
                                         largeTieBelow + 1,
                                         -largeTieBelow,
                                         largeTieAbove,
                                         -largeTieAbove,
                                         tieToFullScale,
                                         tieToFullScale - 1};

    auto seed = 99u;
    auto out = ByteWriter {};

    for (auto i = 0; i < c.numFrames * c.numChannels; ++i)
    {
        auto random = nextRandom(seed);
        auto word = random % 4 == 0
                        ? (std::uint32_t) special[(random >> 8) % special.size()]
                        : random;

        writeTopBytes(out, c.encoding, word);
    }

    return std::move(out.bytes);
}

bool sameBits(const std::vector<float>& a, const std::vector<float>& b)
{
    return std::ranges::equal(
        a,
        b,
        {},
        [](float x) { return std::bit_cast<std::uint32_t>(x); },
        [](float x) { return std::bit_cast<std::uint32_t>(x); });
}

struct OffsetScratch
{
    explicit OffsetScratch(const Case& c)
        : bytes((std::size_t) (c.byteOffset + c.scratchFrames * c.frameBytes()))
        , offset(c.byteOffset)
    {
    }

    Span<std::uint8_t> span()
    {
        return {bytes.data() + offset, (int) bytes.size() - offset};
    }

    Bytes bytes;
    int offset = 0;
};

auto tWriting = test("Files/FrameConversion/writesWhatOneSampleAtATimeWrites") = []
{
    forEachCase(
        [](const Case& c)
        {
            auto channels = awkwardChannels(c);
            auto pointers = std::vector<const float*> {};

            for (auto channel = 0; channel < c.numChannels; ++channel)
                pointers.push_back(c.isNull(channel)
                                       ? nullptr
                                       : channels[(std::size_t) channel].data());

            auto scratch = OffsetScratch {c};
            auto sink = MemorySink {};
            auto written = Files::Detail::writeFrames(sink,
                                                      scratch.span(),
                                                      c.encoding,
                                                      pointers.data(),
                                                      c.numChannels,
                                                      c.numFrames);

            check(written == c.numFrames, c.describe());
            check(sink.getData() == encodeOneByOne(c, channels), c.describe());
        });
};

auto tReading = test("Files/FrameConversion/readsWhatOneSampleAtATimeReads") = []
{
    forEachCase(
        [](const Case& c)
        {
            auto bytes =
                c.encoding == Encoding::float32LE
                    ? encodeOneByOne({c.encoding, c.numChannels, c.numFrames},
                                     awkwardChannels(c))
                    : awkwardBytes(c);

            auto expected =
                Channels((std::size_t) c.numChannels,
                         std::vector<float>(
                             (std::size_t) (c.numFrames + guardSamples), untouched));
            auto got = expected;
            auto pointers = std::vector<float*> {};

            for (auto channel = 0; channel < c.numChannels; ++channel)
            {
                pointers.push_back(
                    c.isNull(channel) ? nullptr : got[(std::size_t) channel].data());

                if (c.isNull(channel))
                    continue;

                for (auto frame = 0; frame < c.numFrames; ++frame)
                    expected[(std::size_t) channel][(std::size_t) frame] =
                        decodeOne(bytes.data() + frame * c.frameBytes()
                                      + channel * bytesPerSample(c.encoding),
                                  c.encoding);
            }

            auto source = MemorySource {bytes};
            auto scratch = OffsetScratch {c};
            Files::Detail::readFrames(
                {&source, 0, c.numFrames, c.numChannels, c.encoding},
                scratch.span(),
                0,
                c.numFrames,
                pointers.data());

            for (auto channel = 0; channel < c.numChannels; ++channel)
                check(sameBits(got[(std::size_t) channel],
                               expected[(std::size_t) channel]),
                      c.describe());
        });
};
} // namespace
} // namespace FilesFrameConversionTests
