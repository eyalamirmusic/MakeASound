#include "AiffWriter.h"
#include "../Common/ByteOrder.h"
#include "AiffFormat.h"
#include "FrameWriting.h"

#include <cmath>
#include <string_view>

namespace MakeASound::Files
{
namespace AiffLayout
{
using ByteBuilder = Detail::ByteBuilder<std::endian::big>;

constexpr auto maxSizeField = std::int64_t {0xffffffffll};

int bytesPerSample(BitDepth depth) noexcept
{
    switch (depth)
    {
        case BitDepth::pcm8:
            return 1;
        case BitDepth::pcm16:
            return 2;
        case BitDepth::pcm24:
            return 3;
        case BitDepth::pcm32:
        case BitDepth::float32:
            return 4;
        case BitDepth::float64:
            return 8;
    }

    return 0;
}

bool isFloat(BitDepth depth) noexcept
{
    return depth == BitDepth::float32 || depth == BitDepth::float64;
}

Detail::Encoding encodingFor(BitDepth depth, bool littleEndian) noexcept
{
    using Detail::Encoding;

    switch (depth)
    {
        case BitDepth::pcm8:
            return Encoding::signed8;
        case BitDepth::pcm16:
            return littleEndian ? Encoding::int16LE : Encoding::int16BE;
        case BitDepth::pcm24:
            return littleEndian ? Encoding::int24LE : Encoding::int24BE;
        case BitDepth::pcm32:
            return littleEndian ? Encoding::int32LE : Encoding::int32BE;
        case BitDepth::float32:
            return Encoding::float32BE;
        case BitDepth::float64:
            return Encoding::float64BE;
    }

    return Encoding::int16BE;
}

// An AIFF-C compression type and the name COMM gives it.
struct Compression
{
    FourCC type;
    std::string_view name;
};

Compression compressionFor(BitDepth depth) noexcept
{
    if (depth == BitDepth::float32)
        return {"fl32", "32-bit floating point"};

    if (depth == BitDepth::float64)
        return {"fl64", "64-bit floating point"};

    return {"sowt", "little endian"};
}

// A Pascal string: a length byte, the text, and a zero when that count is odd.
void appendPascalString(ByteBuilder& out, std::string_view text)
{
    out.u8((std::uint32_t) text.size()).append(text);
    out.zeros((text.size() + 1) & 1);
}
} // namespace AiffLayout

AiffWriter::~AiffWriter()
{
    if (sink == nullptr)
        return;

    // finish() builds the final header and asks the sink to write it, either of
    // which may throw (std::bad_alloc, a consumer's sink); nothing may leave a
    // destructor. A caller that needs to know calls finish() itself.
    try
    {
        finish();
    }
    catch (...)
    {
        sink = nullptr;
    }
}

bool AiffWriter::open(ByteSink& newSink, const AiffWriterOptions& options)
{
    using namespace AiffLayout;

    if (sink != nullptr)
        return false;

    auto rateOk = std::isfinite(options.sampleRate) && options.sampleRate > 0.0;

    if (!rateOk || bytesPerSample(options.bitDepth) == 0 || options.numChannels < 1
        || options.numChannels > 32767)
        return false;

    if (options.littleEndian && options.bitDepth != BitDepth::pcm16)
        return false;

    depth = options.bitDepth;
    numChannels = options.numChannels;
    rate = options.sampleRate;
    littleEndian = options.littleEndian;
    headerStart = newSink.position();
    dataBytes = 0;
    frames = 0;
    failed = false;

    // The header of a finished file with no frames, so the sink holds a valid AIFF.
    auto header = buildHeader();
    headerBytes = (std::int64_t) header.size();

    if (!newSink.write(header))
        return false;

    scratch =
        Detail::makeWriteScratch(numChannels, encodingFor(depth, littleEndian));
    sink = &newSink;
    return true;
}

std::vector<std::uint8_t> AiffWriter::buildHeader() const
{
    using namespace AiffLayout;

    auto isAifc = littleEndian || isFloat(depth);
    auto sampleSize = (std::uint32_t) bytesPerSample(depth) * 8;

    auto out = ByteBuilder {};
    out.id("FORM").u32(0).id(isAifc ? FourCC("AIFC") : FourCC("AIFF"));

    if (isAifc)
        out.id("FVER").u32(4).u32(Detail::aifcVersion1);

    auto common = ByteBuilder {};
    common.u16((std::uint32_t) numChannels)
        .u32((std::uint32_t) frames)
        .u16(sampleSize)
        .append(Detail::doubleToExtended(rate));

    if (isAifc)
    {
        auto compression = compressionFor(depth);
        common.id(compression.type);
        appendPascalString(common, compression.name);
    }

    out.chunk("COMM", common.bytes);

    // SSND: its size, then an offset and a block size of 0 before the samples.
    out.id("SSND").u32((std::uint32_t) (8 + dataBytes)).u32(0).u32(0);

    auto formSize =
        (std::int64_t) out.bytes.size() - 8 + dataBytes + (dataBytes & 1);
    ByteOrder::storeU32BE(out.bytes.data() + 4, (std::uint32_t) formSize);
    return std::move(out.bytes);
}

bool AiffWriter::isOpen() const noexcept
{
    return sink != nullptr;
}

template <typename Sample>
bool AiffWriter::appendFrames(const Sample* const* channels, int numFramesToWrite)
{
    using namespace AiffLayout;

    if (sink == nullptr || failed || numFramesToWrite < 0 || channels == nullptr)
        return false;

    if (numFramesToWrite == 0)
        return true;

    auto frameBytes = numChannels * bytesPerSample(depth);
    auto data = dataBytes + (std::int64_t) numFramesToWrite * frameBytes;

    // The FORM size is the largest field (the SSND size and the frame count are
    // smaller); a write that would take it past 32 bits is refused without failing
    // the writer.
    if (headerBytes - 8 + data + (data & 1) > maxSizeField
        || frames + numFramesToWrite > maxSizeField)
        return false;

    auto written = Detail::writeFrames(*sink,
                                       Span<std::uint8_t>(scratch),
                                       encodingFor(depth, littleEndian),
                                       channels,
                                       numChannels,
                                       numFramesToWrite);
    frames += written;
    dataBytes += (std::int64_t) written * frameBytes;

    if (written < numFramesToWrite)
    {
        failed = true;
        return false;
    }

    return true;
}

bool AiffWriter::write(const float* const* channels, int numFramesToWrite)
{
    return appendFrames(channels, numFramesToWrite);
}

bool AiffWriter::writeInt32(const std::int32_t* const* channels,
                            int numFramesToWrite)
{
    return appendFrames(channels, numFramesToWrite);
}

bool AiffWriter::finish()
{
    if (sink == nullptr)
        return false;

    auto ok = !failed;

    if ((dataBytes & 1) != 0)
    {
        const std::uint8_t pad[1] = {0};
        ok = sink->write(pad) && ok;
    }

    auto end = sink->position();
    auto header = buildHeader();
    ok = sink->seek(headerStart) && sink->write(header) && sink->seek(end) && ok;

    sink = nullptr;
    scratch.clear();
    return ok;
}

std::int64_t AiffWriter::framesWritten() const noexcept
{
    return frames;
}
} // namespace MakeASound::Files
