#include "FlacReader.h"
#include "ConversionRules.h"
#include "FlacPriming.h"
#include "MemoryStreams.h"

#include <FLAC/stream_decoder.h>

#include <algorithm>
#include <limits>
#include <type_traits>
#include <vector>

namespace MakeASound::Files
{
namespace FlacDecoding
{
struct DeleteDecoder
{
    void operator()(FLAC__StreamDecoder* decoder) const noexcept
    {
        FLAC__stream_decoder_delete(decoder);
    }
};

using Handle = std::unique_ptr<FLAC__StreamDecoder, DeleteDecoder>;

// Frames silentFrom to start were not decodable; start to end are in the samples.
struct Block
{
    bool covers(std::int64_t frame) const noexcept
    {
        return frame >= silentFrom && frame < end;
    }

    std::int64_t silentFrom = 0;
    std::int64_t start = 0;
    std::int64_t end = 0;
};

// Frames given up on when a search for them ran out of its byte allowance.
struct GivenUpRange
{
    bool covers(std::int64_t frame) const noexcept
    {
        return frame >= start && frame < end;
    }

    // Doubles when reading on from it fails again.
    void growToCover(std::int64_t frame, std::int64_t blockFrames) noexcept
    {
        auto blockStart = frame - frame % blockFrames;
        auto blockEnd = blockStart + blockFrames;
        auto readsOn = end > start && frame >= end && blockStart <= end;

        if (readsOn)
            end = blockEnd + (end - start);
        else
            *this = {blockStart, blockEnd};
    }

    std::int64_t start = 0;
    std::int64_t end = 0;
};

bool isSupported(const FLAC__StreamMetadata_StreamInfo& info) noexcept
{
    return info.channels >= 1 && info.channels <= FLAC__MAX_CHANNELS
           && info.sample_rate > 0
           && info.bits_per_sample >= FLAC__MIN_BITS_PER_SAMPLE
           && info.bits_per_sample <= FLAC__MAX_BITS_PER_SAMPLE
           && info.max_blocksize >= FLAC__MIN_BLOCK_SIZE;
}

template <typename Sample>
void clear(int numChannels, Sample* const* dest, int start, int count) noexcept
{
    if (count <= 0)
        return;

    for (auto channel = 0; channel < numChannels; ++channel)
        if (auto* out = dest[channel])
            std::fill_n(out + start, count, Sample {});
}

template <typename Sample>
void copy(const std::int32_t* in, Sample* out, int count) noexcept
{
    if constexpr (std::is_same_v<Sample, float>)
        std::transform(in, in + count, out, Detail::fromFullScale);
    else
        std::copy_n(in, count, out);
}
} // namespace FlacDecoding

struct FlacReader::Decoder
{
    explicit Decoder(ByteSource& sourceToRead) noexcept
        : source(&sourceToRead)
    {
    }

    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    bool readMetadata()
    {
        allowForDecoding();
        handle.reset(FLAC__stream_decoder_new());

        if (handle == nullptr)
            return false;

        auto status = FLAC__stream_decoder_init_stream(handle.get(),
                                                       onRead,
                                                       onSeek,
                                                       onTell,
                                                       onLength,
                                                       onEndOfSource,
                                                       onBlock,
                                                       onMetadata,
                                                       onError,
                                                       this);

        return status == FLAC__STREAM_DECODER_INIT_STATUS_OK
               && FLAC__stream_decoder_process_until_end_of_metadata(handle.get())
               && FLAC__stream_decoder_get_state(handle.get())
                      == FLAC__STREAM_DECODER_SEARCH_FOR_FRAME_SYNC
               && hasInfo && FlacDecoding::isSupported(info);
    }

    bool prepareToRead()
    {
        if (!rememberNextByte())
            return false;

        firstFrameByte = nextByte;

        if (!prime())
            return false;

        samples.assign((std::size_t) numChannels() * info.max_blocksize, 0);

        auto statedLength = (std::int64_t) info.total_samples;
        auto isCredible = statedLength > 0 && fitsInSource(statedLength);
        numFrames = isCredible ? statedLength : findDecodedLength();
        decodableEnd = numFrames;
        return numFrames > 0 && fitsInSource(numFrames);
    }

    int numChannels() const noexcept { return (int) info.channels; }

    template <typename Sample>
    void read(std::int64_t first,
              int count,
              Sample* const* dest,
              int destOffset) noexcept
    {
        auto done = 0;
        allowForDecoding();

        while (done < count)
        {
            auto frame = first + done;

            if (!block.covers(frame) && givenUp.covers(frame))
            {
                auto run =
                    (int) std::min<std::int64_t>(count - done, givenUp.end - frame);
                FlacDecoding::clear(numChannels(), dest, destOffset + done, run);
                done += run;
                continue;
            }

            if (!block.covers(frame) && !decodeBlockCovering(frame))
            {
                if (allowanceRanOut())
                    givenUp.growToCover(frame, info.max_blocksize);

                break;
            }

            auto isSilent = frame < block.start;
            auto runEnd = isSilent ? block.start : block.end;
            auto run = (int) std::min<std::int64_t>(count - done, runEnd - frame);

            if (isSilent)
                FlacDecoding::clear(numChannels(), dest, destOffset + done, run);
            else
                copyFromBlock(frame, run, dest, destOffset + done);

            done += run;
        }

        FlacDecoding::clear(numChannels(), dest, destOffset + done, count - done);
    }

    ByteSource* source;
    FLAC__StreamMetadata_StreamInfo info {};
    bool hasInfo = false;
    std::int64_t numFrames = 0;

private:
    using Block = FlacDecoding::Block;

    static constexpr auto decoderBufferBytes = std::int64_t {8192};
    static constexpr auto smallSourceAllowance = std::int64_t {16} << 20;

    static Decoder& from(void* client) noexcept
    {
        return *static_cast<Decoder*>(client);
    }

    static FLAC__StreamDecoderReadStatus onRead(const FLAC__StreamDecoder*,
                                                FLAC__byte* buffer,
                                                std::size_t* numBytes,
                                                void* client) noexcept
    {
        auto& self = from(client);

        if (self.allowanceRanOut())
        {
            *numBytes = 0;
            return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
        }

        auto got =
            self.source->read(self.offset, Span<std::uint8_t>(buffer, *numBytes));

        if (got <= 0)
        {
            *numBytes = 0;
            return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
        }

        self.offset += got;
        self.allowance -= got;
        *numBytes = (std::size_t) got;
        return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
    }

    static FLAC__StreamDecoderSeekStatus
        onSeek(const FLAC__StreamDecoder*, FLAC__uint64 byte, void* client) noexcept
    {
        if (byte > (FLAC__uint64) std::numeric_limits<std::int64_t>::max())
            return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;

        from(client).offset = (std::int64_t) byte;
        return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
    }

    static FLAC__StreamDecoderTellStatus
        onTell(const FLAC__StreamDecoder*, FLAC__uint64* byte, void* client) noexcept
    {
        *byte = (FLAC__uint64) from(client).offset;
        return FLAC__STREAM_DECODER_TELL_STATUS_OK;
    }

    static FLAC__StreamDecoderLengthStatus onLength(const FLAC__StreamDecoder*,
                                                    FLAC__uint64* length,
                                                    void* client) noexcept
    {
        *length = (FLAC__uint64) from(client).source->size();
        return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
    }

    static FLAC__bool onEndOfSource(const FLAC__StreamDecoder*,
                                    void* client) noexcept
    {
        return from(client).isAtEndOfSource();
    }

    static FLAC__StreamDecoderWriteStatus onBlock(const FLAC__StreamDecoder*,
                                                  const FLAC__Frame* frame,
                                                  const FLAC__int32* const* planes,
                                                  void* client) noexcept
    {
        from(client).keep(frame->header, planes);
        return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
    }

    static void onMetadata(const FLAC__StreamDecoder*,
                           const FLAC__StreamMetadata* metadata,
                           void* client) noexcept
    {
        auto& self = from(client);
        self.info = metadata->data.stream_info;
        self.hasInfo = true;
    }

    static void onError(const FLAC__StreamDecoder*,
                        FLAC__StreamDecoderErrorStatus,
                        void* client) noexcept
    {
        from(client).allowance -= decoderBufferBytes;
    }

    bool isAtEndOfSource() const noexcept { return offset >= source->size(); }

    void allowForDecoding() noexcept
    {
        constexpr auto passesOverSource = 4;

        allowance = source->size() * passesOverSource + smallSourceAllowance;
    }

    void allowForSeeking() noexcept
    {
        constexpr auto largestBlocksRead = 256;
        auto largestBlockBytes = samples.size() * sizeof(std::int32_t);

        allowance = (std::int64_t) largestBlockBytes * largestBlocksRead
                    + smallSourceAllowance;
    }

    bool allowanceRanOut() const noexcept { return allowance <= 0; }

    void refundProgress(std::int64_t allowanceBefore,
                        std::int64_t byteBefore) noexcept
    {
        auto spent = allowanceBefore - allowance;
        auto needed = nextByte - byteBefore + decoderBufferBytes;
        allowance += std::min(spent, needed);
    }

    void keep(const FLAC__FrameHeader& header,
              const FLAC__int32* const* planes) noexcept
    {
        auto untrimmedBlockSize = FLAC__stream_decoder_get_blocksize(handle.get());
        auto contradictsStreamInfo =
            header.channels != info.channels
            || header.bits_per_sample != info.bits_per_sample
            || untrimmedBlockSize > info.max_blocksize;

        if (samples.empty() || contradictsStreamInfo)
            return;

        auto shift = 32 - (int) info.bits_per_sample;

        for (auto channel = 0; channel < numChannels(); ++channel)
            std::transform(
                planes[channel],
                planes[channel] + header.blocksize,
                plane(channel),
                [shift](FLAC__int32 sample) noexcept
                { return (std::int32_t) ((std::uint32_t) sample << shift); });

        block.start = (std::int64_t) header.number.sample_number;
        block.silentFrom = block.start;
        block.end = block.start + header.blocksize;
    }

    std::int32_t* plane(int channel) noexcept
    {
        return samples.data() + (std::size_t) channel * info.max_blocksize;
    }

    template <typename Sample>
    void copyFromBlock(std::int64_t frame,
                       int count,
                       Sample* const* dest,
                       int destOffset) noexcept
    {
        for (auto channel = 0; channel < numChannels(); ++channel)
            if (auto* out = dest[channel])
                FlacDecoding::copy(
                    plane(channel) + (frame - block.start), out + destOffset, count);
    }

    bool prime()
    {
        auto silence = MemorySource(Detail::makeFlacPrimingFrames(
            numChannels(), (int) info.bits_per_sample, (int) info.max_blocksize));
        auto* file = source;

        source = &silence;
        auto primed = restartAt(0);

        for (auto frame = 0; frame < Detail::numFlacPrimingFrames; ++frame)
            primed = primed && decodeFrame();

        source = file;
        return primed && restartAt(firstFrameByte);
    }

    bool fitsInSource(std::int64_t length) const noexcept
    {
        constexpr auto smallestHeaderBytes = 6;
        constexpr auto smallestSubframeBytes = 1;
        constexpr auto checksumBytes = 2;

        auto smallestBlockBytes = smallestHeaderBytes
                                  + numChannels() * smallestSubframeBytes
                                  + checksumBytes;
        auto mostBlocks = (source->size() - firstFrameByte) / smallestBlockBytes;
        auto largestBlock = (std::int64_t) info.max_blocksize;
        auto blocksNeeded = (length + largestBlock - 1) / largestBlock;
        return blocksNeeded <= mostBlocks;
    }

    std::int64_t findDecodedLength() noexcept
    {
        allowForDecoding();

        while (decodeNextBlock())
        {
        }

        auto length = block.end;
        block = {};
        nextByte = firstFrameByte;
        return length;
    }

    bool restartAt(std::int64_t byte) noexcept
    {
        offset = byte;
        return FLAC__stream_decoder_flush(handle.get());
    }

    bool decodeFrame() noexcept
    {
        return FLAC__stream_decoder_process_single(handle.get())
               && FLAC__stream_decoder_get_state(handle.get())
                      == FLAC__STREAM_DECODER_SEARCH_FOR_FRAME_SYNC;
    }

    bool rememberNextByte() noexcept
    {
        auto byte = FLAC__uint64 {};

        if (!FLAC__stream_decoder_get_decode_position(handle.get(), &byte))
            return false;

        nextByte = (std::int64_t) byte;
        return true;
    }

    bool decodeBlockCovering(std::int64_t frame) noexcept
    {
        if (frame >= decodableEnd)
            return false;

        if (frame == block.end)
            return decodeOnTo(frame);

        if (!seekToOrBefore(frame))
        {
            block = {};
            nextByte = firstFrameByte;
        }

        allowForDecoding();
        return decodeOnTo(frame);
    }

    bool seekToOrBefore(std::int64_t frame) noexcept
    {
        allowForSeeking();

        for (auto stepBack = std::int64_t {0};
             stepBack < frame && !allowanceRanOut();
             stepBack = std::max<std::int64_t>(info.max_blocksize, stepBack * 2))
            if (seekTo(frame - stepBack))
                return true;

        return false;
    }

    bool decodeOnTo(std::int64_t frame) noexcept
    {
        while (!block.covers(frame))
            if (!decodeNextBlock())
                return false;

        return true;
    }

    bool seekTo(std::int64_t frame) noexcept
    {
        auto hasFixedBlockSize = info.min_blocksize == info.max_blocksize;
        auto target = hasFixedBlockSize ? frame - frame % info.max_blocksize : frame;

        block = {};

        return restartAt(firstFrameByte)
               && FLAC__stream_decoder_seek_absolute(handle.get(),
                                                     (FLAC__uint64) target)
               && block.covers(target) && rememberNextByte();
    }

    bool decodeNextBlock() noexcept
    {
        auto expected = block.end;
        auto allowanceBefore = allowance;
        auto byteBefore = nextByte;

        while (restartAt(nextByte) && decodeFrame() && rememberNextByte())
        {
            if (block.end > expected)
            {
                refundProgress(allowanceBefore, byteBefore);
                block.silentFrom = std::min(block.start, expected);
                return true;
            }
        }

        if (isAtEndOfSource() && !allowanceRanOut())
            decodableEnd = std::min(decodableEnd, expected);

        block = {expected, expected, expected};
        return false;
    }

    FlacDecoding::Handle handle;
    std::int64_t offset = 0;
    std::int64_t firstFrameByte = 0;
    std::int64_t nextByte = 0;
    std::int64_t decodableEnd = 0;
    std::int64_t allowance = 0;
    FlacDecoding::GivenUpRange givenUp;
    Block block;
    std::vector<std::int32_t> samples;
};

namespace FlacDecoding
{
template <typename Decoder, typename Sample>
void read(Decoder& decoder,
          std::int64_t numFrames,
          std::int64_t startFrame,
          int numFramesToRead,
          Sample* const* dest) noexcept
{
    auto before = 0;

    if (startFrame < 0)
        before = startFrame <= -std::int64_t {numFramesToRead} ? numFramesToRead
                                                               : (int) -startFrame;

    auto first = startFrame + before;
    auto inside = 0;

    if (before < numFramesToRead && first < numFrames)
        inside = (int) std::min<std::int64_t>(numFramesToRead - before,
                                              numFrames - first);

    auto after = before + inside;
    clear(decoder.numChannels(), dest, 0, before);
    decoder.read(first, inside, dest, before);
    clear(decoder.numChannels(), dest, after, numFramesToRead - after);
}
} // namespace FlacDecoding

FlacReader::FlacReader() = default;
FlacReader::~FlacReader() = default;

bool FlacReader::open(ByteSource& source)
{
    forget();

    auto opened = std::make_unique<Decoder>(source);

    if (!opened->readMetadata() || !opened->prepareToRead())
        return false;

    channels = opened->numChannels();
    rate = (double) opened->info.sample_rate;
    bits = (int) opened->info.bits_per_sample;
    frames = opened->numFrames;
    decoder = std::move(opened);
    return true;
}

bool FlacReader::isOpen() const noexcept
{
    return decoder != nullptr;
}

int FlacReader::numChannels() const noexcept
{
    return channels;
}

double FlacReader::sampleRate() const noexcept
{
    return rate;
}

int FlacReader::bitDepth() const noexcept
{
    return bits;
}

std::int64_t FlacReader::numFrames() const noexcept
{
    return frames;
}

bool FlacReader::read(std::int64_t startFrame,
                      int numFramesToRead,
                      float* const* dest) noexcept
{
    if (!isOpen() || numFramesToRead < 0 || dest == nullptr)
        return false;

    FlacDecoding::read(*decoder, frames, startFrame, numFramesToRead, dest);
    return true;
}

bool FlacReader::readInt32(std::int64_t startFrame,
                           int numFramesToRead,
                           std::int32_t* const* dest) noexcept
{
    if (!isOpen() || numFramesToRead < 0 || dest == nullptr)
        return false;

    FlacDecoding::read(*decoder, frames, startFrame, numFramesToRead, dest);
    return true;
}

void FlacReader::forget() noexcept
{
    decoder.reset();
    channels = 0;
    rate = 0.0;
    bits = 0;
    frames = 0;
}
} // namespace MakeASound::Files
