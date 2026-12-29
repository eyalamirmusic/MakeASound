// The conversion between ASIO's channel buffers and floats, for every sample type.

#include <MakeASound/ASIO/SampleConversion.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>
#include <vector>

namespace ASIOSampleConversionTests
{
using namespace nano;
using namespace MakeASound::ASIO;

namespace
{
using Bytes = std::vector<std::uint8_t>;
using Floats = std::vector<float>;

constexpr auto infinity = std::numeric_limits<float>::infinity();
constexpr auto notANumber = std::numeric_limits<float>::quiet_NaN();
constexpr auto guardByte = std::uint8_t {0xA5};
constexpr auto untouched = -123.0f;

// Little-endian bytes; the big-endian type of a pair has them reversed.
struct IntegerFormat
{
    ASIOSampleType little = ASIOSTLastEntry;
    ASIOSampleType big = ASIOSTLastEntry;
    int bits = 0;
    Bytes half;
    Bytes minusOne;
    Bytes highest;
    Bytes minusOneStep;
};

const std::vector<IntegerFormat>& integerFormats()
{
    static const auto formats = std::vector<IntegerFormat> {
        {ASIOSTInt16LSB,
         ASIOSTInt16MSB,
         16,
         {0x00, 0x40},
         {0x00, 0x80},
         {0xFF, 0x7F},
         {0xFF, 0xFF}},
        {ASIOSTInt24LSB,
         ASIOSTInt24MSB,
         24,
         {0x00, 0x00, 0x40},
         {0x00, 0x00, 0x80},
         {0xFF, 0xFF, 0x7F},
         {0xFF, 0xFF, 0xFF}},
        {ASIOSTInt32LSB,
         ASIOSTInt32MSB,
         32,
         {0x00, 0x00, 0x00, 0x40},
         {0x00, 0x00, 0x00, 0x80},
         {0xFF, 0xFF, 0xFF, 0x7F},
         {0xFF, 0xFF, 0xFF, 0xFF}},
        {ASIOSTInt32LSB16,
         ASIOSTInt32MSB16,
         16,
         {0x00, 0x40, 0x00, 0x00},
         {0x00, 0x80, 0xFF, 0xFF},
         {0xFF, 0x7F, 0x00, 0x00},
         {0xFF, 0xFF, 0xFF, 0xFF}},
        {ASIOSTInt32LSB18,
         ASIOSTInt32MSB18,
         18,
         {0x00, 0x00, 0x01, 0x00},
         {0x00, 0x00, 0xFE, 0xFF},
         {0xFF, 0xFF, 0x01, 0x00},
         {0xFF, 0xFF, 0xFF, 0xFF}},
        {ASIOSTInt32LSB20,
         ASIOSTInt32MSB20,
         20,
         {0x00, 0x00, 0x04, 0x00},
         {0x00, 0x00, 0xF8, 0xFF},
         {0xFF, 0xFF, 0x07, 0x00},
         {0xFF, 0xFF, 0xFF, 0xFF}},
        {ASIOSTInt32LSB24,
         ASIOSTInt32MSB24,
         24,
         {0x00, 0x00, 0x40, 0x00},
         {0x00, 0x00, 0x80, 0xFF},
         {0xFF, 0xFF, 0x7F, 0x00},
         {0xFF, 0xFF, 0xFF, 0xFF}},
    };

    return formats;
}

const std::vector<ASIOSampleType>& supportedTypes()
{
    static const auto types = []
    {
        auto result = std::vector<ASIOSampleType> {
            ASIOSTFloat32LSB, ASIOSTFloat32MSB, ASIOSTFloat64LSB, ASIOSTFloat64MSB};

        for (auto& format: integerFormats())
        {
            result.push_back(format.little);
            result.push_back(format.big);
        }

        return result;
    }();

    return types;
}

Bytes reversed(const Bytes& bytes)
{
    return {bytes.rbegin(), bytes.rend()};
}

std::string describe(ASIOSampleType type)
{
    return "sample type " + std::to_string(type);
}

Bytes encode(ASIOSampleType type, const Floats& samples)
{
    auto count = (int) samples.size();
    auto bytes = Bytes((std::size_t) (count * getBytesPerSample(type)));
    fromFloat(type, samples.data(), bytes.data(), count);
    return bytes;
}

Floats decode(ASIOSampleType type, const Bytes& bytes)
{
    auto samples = Floats(bytes.size() / (std::size_t) getBytesPerSample(type));
    toFloat(type, bytes.data(), samples.data(), (int) samples.size());
    return samples;
}

// Long enough for whole vectors, whole blocks and a remainder of each.
void checkEncodesTo(ASIOSampleType type, float sample, const Bytes& expected)
{
    constexpr auto count = 531;
    auto bytes = encode(type, Floats(count, sample));
    auto wanted = Bytes {};

    for (auto i = 0; i < count; ++i)
        wanted.insert(wanted.end(), expected.begin(), expected.end());

    check(bytes == wanted, describe(type) + " from " + std::to_string(sample));
}

void checkDecodesTo(ASIOSampleType type, const Bytes& sample, float expected)
{
    constexpr auto count = 531;
    auto bytes = Bytes {};

    for (auto i = 0; i < count; ++i)
        bytes.insert(bytes.end(), sample.begin(), sample.end());

    check(decode(type, bytes) == Floats(count, expected),
          describe(type) + " to " + std::to_string(expected));
}

void checkBothWays(ASIOSampleType type, float sample, const Bytes& bytes)
{
    checkEncodesTo(type, sample, bytes);
    checkDecodesTo(type, bytes, sample);
}

Floats makeRamp(int count)
{
    auto ramp = Floats((std::size_t) count);

    for (auto i = 0; i < count; ++i)
        ramp[(std::size_t) i] = 2.0f * (float) i / (float) (count - 1) - 1.0f;

    return ramp;
}

auto tSizes = test("ASIO/SampleConversion/sizes") = []
{
    check(getBytesPerSample(ASIOSTInt16LSB) == 2);
    check(getBytesPerSample(ASIOSTInt16MSB) == 2);
    check(getBytesPerSample(ASIOSTInt24LSB) == 3);
    check(getBytesPerSample(ASIOSTInt24MSB) == 3);
    check(getBytesPerSample(ASIOSTInt32LSB) == 4);
    check(getBytesPerSample(ASIOSTInt32MSB24) == 4);
    check(getBytesPerSample(ASIOSTFloat32LSB) == 4);
    check(getBytesPerSample(ASIOSTFloat64MSB) == 8);

    for (auto type: supportedTypes())
        check(isSupported(type), describe(type));
};

auto tUnsupported = test("ASIO/SampleConversion/unsupportedTypes") = []
{
    for (auto type: {ASIOSampleType {ASIOSTDSDInt8LSB1},
                     ASIOSampleType {ASIOSTDSDInt8MSB1},
                     ASIOSampleType {ASIOSTDSDInt8NER8},
                     ASIOSampleType {ASIOSTLastEntry},
                     ASIOSampleType {-1}})
    {
        check(!isSupported(type), describe(type));
        check(getBytesPerSample(type) == 0, describe(type));

        auto bytes = Bytes(8, guardByte);
        auto samples = Floats(4, 0.5f);

        fromFloat(type, samples.data(), bytes.data(), 4);
        check(bytes == Bytes(8, guardByte), describe(type));

        toFloat(type, bytes.data(), samples.data(), 4);
        check(samples == Floats(4, 0.0f), describe(type));
    }
};

auto tIntegerPatterns = test("ASIO/SampleConversion/integerBytes") = []
{
    for (auto& format: integerFormats())
    {
        auto silence = Bytes(format.half.size(), 0);
        auto step = std::ldexp(1.0f, 1 - format.bits);

        for (auto isBig: {false, true})
        {
            auto type = isBig ? format.big : format.little;
            auto inOrder = [&](const Bytes& bytes)
            { return isBig ? reversed(bytes) : bytes; };

            checkBothWays(type, 0.0f, silence);
            checkBothWays(type, 0.5f, inOrder(format.half));
            checkBothWays(type, -1.0f, inOrder(format.minusOne));
            checkBothWays(type, -step, inOrder(format.minusOneStep));
        }
    }
};

auto tFloatPatterns = test("ASIO/SampleConversion/floatBytes") = []
{
    auto single = Bytes {0x00, 0x00, 0x40, 0xBF};
    auto twice = Bytes {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE8, 0xBF};

    checkBothWays(ASIOSTFloat32LSB, -0.75f, single);
    checkBothWays(ASIOSTFloat32MSB, -0.75f, reversed(single));
    checkBothWays(ASIOSTFloat64LSB, -0.75f, twice);
    checkBothWays(ASIOSTFloat64MSB, -0.75f, reversed(twice));
};

// 0x1234 and 0x123456 have no two bytes alike, so a swap of any two shows.
auto tByteOrder = test("ASIO/SampleConversion/byteOrder") = []
{
    auto from16 = (float) 0x1234 / 32768.0f;
    auto from24 = (float) 0x123456 / 8388608.0f;

    checkBothWays(ASIOSTInt16LSB, from16, {0x34, 0x12});
    checkBothWays(ASIOSTInt16MSB, from16, {0x12, 0x34});
    checkBothWays(ASIOSTInt24LSB, from24, {0x56, 0x34, 0x12});
    checkBothWays(ASIOSTInt24MSB, from24, {0x12, 0x34, 0x56});
    checkDecodesTo(ASIOSTInt32LSB, {0x00, 0x56, 0x34, 0x12}, from24);
    checkDecodesTo(ASIOSTInt32MSB, {0x12, 0x34, 0x56, 0x00}, from24);
    checkBothWays(ASIOSTInt32LSB24, from24, {0x56, 0x34, 0x12, 0x00});
    checkBothWays(ASIOSTInt32MSB24, from24, {0x00, 0x12, 0x34, 0x56});
};

auto tPadding = test("ASIO/SampleConversion/paddingAboveTheSampleIsIgnored") = []
{
    checkDecodesTo(ASIOSTInt32LSB24, {0x00, 0x00, 0x40, 0xFF}, 0.5f);
    checkDecodesTo(ASIOSTInt32LSB24, {0x00, 0x00, 0x80, 0x00}, -1.0f);
    checkDecodesTo(ASIOSTInt32MSB16, {0xAB, 0xCD, 0x40, 0x00}, 0.5f);
};

auto tClamping = test("ASIO/SampleConversion/integersClamp") = []
{
    for (auto& format: integerFormats())
    {
        for (auto sample: {1.0f, 1.5f, 1.0e30f, infinity})
        {
            checkEncodesTo(format.little, sample, format.highest);
            checkEncodesTo(format.big, sample, reversed(format.highest));
        }

        for (auto sample: {-1.0f, -1.5f, -1.0e30f, -infinity})
        {
            checkEncodesTo(format.little, sample, format.minusOne);
            checkEncodesTo(format.big, sample, reversed(format.minusOne));
        }
    }
};

auto tNaN = test("ASIO/SampleConversion/integersTurnNaNIntoSilence") = []
{
    for (auto& format: integerFormats())
    {
        auto silence = Bytes(format.half.size(), 0);
        checkEncodesTo(format.little, notANumber, silence);
        checkEncodesTo(format.big, notANumber, silence);
    }
};

auto tFloatsPassThrough = test("ASIO/SampleConversion/floatsAreNotClamped") = []
{
    auto samples = Floats {2.0f, -3.5f, infinity, -infinity, 1.0e-40f};

    for (auto type:
         {ASIOSTFloat32LSB, ASIOSTFloat32MSB, ASIOSTFloat64LSB, ASIOSTFloat64MSB})
    {
        check(decode(type, encode(type, samples)) == samples, describe(type));

        auto afterNaN = decode(type, encode(type, {notANumber}));
        check(std::isnan(afterNaN[0]), describe(type));
    }
};

auto tRoundTrip = test("ASIO/SampleConversion/roundTripsWithinOneStep") = []
{
    // A float holds 24 bits, so a 32-bit sample is no closer than that.
    constexpr auto floatBits = 24;
    auto ramp = makeRamp(100003);

    for (auto& format: integerFormats())
    {
        auto step = std::ldexp(1.0, 1 - std::min(format.bits, floatBits));

        for (auto type: {format.little, format.big})
        {
            auto result = decode(type, encode(type, ramp));
            auto largestError = 0.0;

            for (auto i = std::size_t {0}; i < ramp.size(); ++i)
                largestError = std::max(
                    largestError, std::abs((double) result[i] - (double) ramp[i]));

            check(largestError <= step, describe(type));
        }
    }
};

auto tUnaligned = test("ASIO/SampleConversion/unalignedBuffers") = []
{
    constexpr auto guardSize = 16;

    for (auto type: supportedTypes())
    {
        for (auto count: {1, 3, 7, 16, 33, 255, 256, 257, 700})
        {
            auto samples = makeRamp(count + 1);
            samples.pop_back();

            auto expectedBytes = encode(type, samples);
            auto expectedSamples = decode(type, expectedBytes);

            for (auto offset = 1; offset < 8; ++offset)
            {
                auto numBytes = (int) expectedBytes.size();
                auto padded =
                    Bytes((std::size_t) (offset + numBytes + guardSize), guardByte);
                fromFloat(type, samples.data(), padded.data() + offset, count);

                auto wanted = Bytes((std::size_t) offset, guardByte);
                wanted.insert(
                    wanted.end(), expectedBytes.begin(), expectedBytes.end());
                wanted.insert(wanted.end(), guardSize, guardByte);
                check(padded == wanted, describe(type));

                auto result = Floats((std::size_t) (count + 1), untouched);
                toFloat(type, padded.data() + offset, result.data(), count);
                check(result.back() == untouched, describe(type));

                result.pop_back();
                check(result == expectedSamples, describe(type));
            }
        }
    }
};

auto tNoSamples = test("ASIO/SampleConversion/zeroSamples") = []
{
    for (auto type: supportedTypes())
    {
        auto bytes = Bytes(8, guardByte);
        auto sample = untouched;

        toFloat(type, bytes.data(), &sample, 0);
        check(sample == untouched, describe(type));

        fromFloat(type, &sample, bytes.data(), 0);
        check(bytes == Bytes(8, guardByte), describe(type));

        toFloat(type, nullptr, nullptr, 0);
        fromFloat(type, nullptr, nullptr, 0);
    }
};
} // namespace
} // namespace ASIOSampleConversionTests
