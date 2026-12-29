#include "FlacWriter.h"
#include "ConversionRules.h"

#include <FLAC/stream_encoder.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <type_traits>
#include <utility>
#include <vector>

namespace MakeASound::Files
{
namespace FlacEncoding
{
struct DeleteEncoder
{
    void operator()(FLAC__StreamEncoder* encoder) const noexcept
    {
        FLAC__stream_encoder_delete(encoder);
    }
};

using Handle = std::unique_ptr<FLAC__StreamEncoder, DeleteEncoder>;

constexpr auto chunkFrames = 1024;
constexpr auto maxCompressionLevel = 8;

int bitsFor(BitDepth depth) noexcept
{
    switch (depth)
    {
        case BitDepth::pcm16:
            return 16;
        case BitDepth::pcm24:
            return 24;
        case BitDepth::pcm8:
        case BitDepth::pcm32:
        case BitDepth::float32:
        case BitDepth::float64:
            return 0;
    }

    return 0;
}

bool isSupported(const FlacWriterOptions& options) noexcept
{
    auto rateOk = std::isfinite(options.sampleRate) && options.sampleRate >= 1.0
                  && options.sampleRate < FLAC__MAX_SAMPLE_RATE + 1.0;

    return rateOk && options.numChannels >= 1
           && options.numChannels <= (int) FLAC__MAX_CHANNELS
           && bitsFor(options.bitDepth) != 0 && options.compressionLevel >= 0
           && options.compressionLevel <= maxCompressionLevel;
}

template <typename Sample>
void convert(const Sample* in, FLAC__int32* out, int count, int shift) noexcept
{
    std::transform(in,
                   in + count,
                   out,
                   [shift](Sample sample) noexcept
                   {
                       if constexpr (std::is_same_v<Sample, float>)
                           return Detail::toFullScale(sample) >> shift;
                       else
                           return sample >> shift;
                   });
}
} // namespace FlacEncoding

struct FlacWriter::Encoder
{
    explicit Encoder(ByteSink& sinkToWrite) noexcept
        : sink(&sinkToWrite)
        , start(sinkToWrite.position())
    {
    }

    Encoder(const Encoder&) = delete;
    Encoder& operator=(const Encoder&) = delete;

    bool open(const FlacWriterOptions& options)
    {
        auto bits = FlacEncoding::bitsFor(options.bitDepth);
        numChannels = options.numChannels;
        shift = 32 - bits;
        samples.assign((std::size_t) numChannels * FlacEncoding::chunkFrames, 0);

        for (auto channel = 0; channel < numChannels; ++channel)
            planes[(std::size_t) channel] = plane(channel);

        return collectHeader(options, bits) && writeHeader();
    }

    template <typename Sample>
    bool write(const Sample* const* channels, int offset, int count)
    {
        for (auto channel = 0; channel < numChannels; ++channel)
        {
            if (auto* in = channels[channel])
                FlacEncoding::convert(in + offset, plane(channel), count, shift);
            else
                std::fill_n(plane(channel), count, 0);
        }

        auto ok = FLAC__stream_encoder_process(
            handle.get(), planes.data(), (std::uint32_t) count);
        failed = !ok;
        rethrowFromSink();
        return ok;
    }

    bool finishStream() noexcept
    {
        return FLAC__stream_encoder_finish(handle.get())
               && FLAC__stream_encoder_get_state(handle.get())
                      == FLAC__STREAM_ENCODER_UNINITIALIZED;
    }

    bool finishSink(bool streamOk)
    {
        rethrowFromSink();

        auto ok = streamOk && !failed;

        if (ok && framesInSink == 0)
            ok = restoreHeader();

        return sink->seek(end) && ok;
    }

    bool failed = false;
    std::int64_t framesInSink = 0;

private:
    bool collectHeader(const FlacWriterOptions& options, int bits)
    {
        handle.reset(FLAC__stream_encoder_new());

        if (handle == nullptr)
            return false;

        auto* flac = handle.get();
        auto rate = (std::uint32_t) options.sampleRate;

        auto configured =
            FLAC__stream_encoder_set_channels(flac, (std::uint32_t) numChannels)
            && FLAC__stream_encoder_set_bits_per_sample(flac, (std::uint32_t) bits)
            && FLAC__stream_encoder_set_sample_rate(flac, rate)
            && FLAC__stream_encoder_set_streamable_subset(
                flac, FLAC__format_sample_rate_is_subset(rate))
            && FLAC__stream_encoder_set_compression_level(
                flac, (std::uint32_t) options.compressionLevel);

        auto ok = configured
                  && FLAC__stream_encoder_init_stream(
                         flac, onWrite, onSeek, onTell, nullptr, this)
                         == FLAC__STREAM_ENCODER_INIT_STATUS_OK;
        rethrowFromSink();
        return ok;
    }

    bool writeHeader()
    {
        if (!sink->write(header))
            return false;

        headerWritten = true;
        end = sink->position();
        return true;
    }

    bool restoreHeader() { return sink->seek(start) && sink->write(header); }

    static Encoder& from(void* client) noexcept
    {
        return *static_cast<Encoder*>(client);
    }

    static FLAC__StreamEncoderWriteStatus onWrite(const FLAC__StreamEncoder*,
                                                  const FLAC__byte* bytes,
                                                  std::size_t numBytes,
                                                  std::uint32_t numFrames,
                                                  std::uint32_t,
                                                  void* client) noexcept
    {
        auto& self = from(client);
        auto ok =
            self.keepingException([&] { return self.accept({bytes, numBytes}); });

        if (!ok)
            return FLAC__STREAM_ENCODER_WRITE_STATUS_FATAL_ERROR;

        self.framesInSink += numFrames;
        return FLAC__STREAM_ENCODER_WRITE_STATUS_OK;
    }

    static FLAC__StreamEncoderSeekStatus
        onSeek(const FLAC__StreamEncoder*, FLAC__uint64 byte, void* client) noexcept
    {
        auto& self = from(client);
        auto ok = self.keepingException(
            [&] { return self.sink->seek(self.start + (std::int64_t) byte); });

        return ok ? FLAC__STREAM_ENCODER_SEEK_STATUS_OK
                  : FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
    }

    static FLAC__StreamEncoderTellStatus
        onTell(const FLAC__StreamEncoder*, FLAC__uint64* byte, void* client) noexcept
    {
        *byte = (FLAC__uint64) from(client).positionInFile();
        return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
    }

    template <typename Fn>
    bool keepingException(Fn&& callSink) noexcept
    {
        try
        {
            return callSink();
        }
        catch (...)
        {
            thrownBySink = std::current_exception();
            return false;
        }
    }

    void rethrowFromSink()
    {
        if (thrownBySink != nullptr)
            std::rethrow_exception(std::exchange(thrownBySink, nullptr));
    }

    bool accept(Span<const std::uint8_t> bytes)
    {
        if (!headerWritten)
        {
            header.insert(header.end(), bytes.begin(), bytes.end());
            return true;
        }

        if (!sink->write(bytes))
            return false;

        end = std::max(end, sink->position());
        return true;
    }

    std::int64_t positionInFile() const noexcept
    {
        return headerWritten ? sink->position() - start
                             : (std::int64_t) header.size();
    }

    FLAC__int32* plane(int channel) noexcept
    {
        return samples.data() + (std::size_t) channel * FlacEncoding::chunkFrames;
    }

    ByteSink* sink;
    std::int64_t start;
    std::int64_t end = 0;
    std::vector<std::uint8_t> header;
    bool headerWritten = false;
    int numChannels = 0;
    int shift = 0;
    std::vector<FLAC__int32> samples;
    std::array<const FLAC__int32*, FLAC__MAX_CHANNELS> planes {};
    std::exception_ptr thrownBySink;
    FlacEncoding::Handle handle;
};

FlacWriter::FlacWriter() = default;

FlacWriter::~FlacWriter()
{
    try
    {
        finish();
    }
    catch (...)
    {
    }
}

bool FlacWriter::open(ByteSink& sink, const FlacWriterOptions& options)
{
    if (encoder != nullptr || !FlacEncoding::isSupported(options))
        return false;

    frames = 0;
    auto opening = std::make_unique<Encoder>(sink);

    if (!opening->open(options))
        return false;

    encoder = std::move(opening);
    return true;
}

bool FlacWriter::isOpen() const noexcept
{
    return encoder != nullptr;
}

template <typename Sample>
bool FlacWriter::appendFrames(const Sample* const* channels, int numFramesToWrite)
{
    if (encoder == nullptr || encoder->failed || numFramesToWrite < 0
        || channels == nullptr)
        return false;

    for (auto done = 0; done < numFramesToWrite;)
    {
        auto count = std::min(numFramesToWrite - done, FlacEncoding::chunkFrames);

        if (!encoder->write(channels, done, count))
            return false;

        done += count;
        frames += count;
    }

    return true;
}

bool FlacWriter::write(const float* const* channels, int numFramesToWrite)
{
    return appendFrames(channels, numFramesToWrite);
}

bool FlacWriter::writeInt32(const std::int32_t* const* channels,
                            int numFramesToWrite)
{
    return appendFrames(channels, numFramesToWrite);
}

bool FlacWriter::finish()
{
    if (encoder == nullptr)
        return false;

    auto closing = std::exchange(encoder, nullptr);
    auto streamOk = closing->finishStream();
    frames = closing->framesInSink;
    return closing->finishSink(streamOk);
}

std::int64_t FlacWriter::framesWritten() const noexcept
{
    auto hasFailed = encoder != nullptr && encoder->failed;
    return hasFailed ? encoder->framesInSink : frames;
}
} // namespace MakeASound::Files
