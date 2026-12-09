#include "OggVorbisReader.h"

// The declarations only: the implementation is compiled once, with its warnings
// silenced, by the stb_vorbis target (CMake/StbVorbisImpl.c).
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

#include <algorithm>
#include <limits>

namespace MakeASound::Files
{
namespace
{
// Frames decoded per call, the most a skipped channel's scratch holds.
constexpr auto scratchFrames = 4096;

void clearFrames(float* const* dest, int channels, int start, int count) noexcept
{
    if (count <= 0)
        return;

    for (auto channel = 0; channel < channels; ++channel)
        if (auto* out = dest[channel])
            std::fill_n(out + start, count, 0.f);
}
} // namespace

struct OggVorbisReader::Decoder
{
    explicit Decoder(stb_vorbis* handleToOwn) noexcept
        : handle(handleToOwn)
    {
    }

    ~Decoder() { stb_vorbis_close(handle); }

    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    stb_vorbis* handle;
};

OggVorbisReader::OggVorbisReader() = default;
OggVorbisReader::~OggVorbisReader() = default;

bool OggVorbisReader::open(ByteSource& source)
{
    forget();

    auto size = source.size();

    if (size <= 0 || size > std::numeric_limits<int>::max())
        return false;

    auto total = static_cast<int>(size);
    bytes.resize(static_cast<std::size_t>(total));

    auto done = 0;

    while (done < total)
    {
        auto got =
            source.read(done, Span<std::uint8_t>(bytes.data() + done, total - done));

        if (got <= 0)
            break;

        done += got;
    }

    if (done < total)
    {
        forget();
        return false;
    }

    auto error = 0;
    auto* handle = stb_vorbis_open_memory(bytes.data(), total, &error, nullptr);

    if (handle == nullptr)
    {
        forget();
        return false;
    }

    decoder = std::make_unique<Decoder>(handle);

    auto info = stb_vorbis_get_info(handle);
    auto length = stb_vorbis_stream_length_in_samples(handle);

    // The length comes from the last page, found by seeking to the end: back to
    // the first frame, so reading starts where a fresh decoder does.
    if (info.channels <= 0 || info.sample_rate == 0
        || length == std::numeric_limits<unsigned int>::max()
        || stb_vorbis_seek_start(handle) == 0)
    {
        forget();
        return false;
    }

    channels = info.channels;
    rate = static_cast<double>(info.sample_rate);
    frames = static_cast<std::int64_t>(length);
    position = 0;

    scratch.assign(static_cast<std::size_t>(channels * scratchFrames), 0.f);
    pointers.assign(static_cast<std::size_t>(channels), nullptr);
    return true;
}

bool OggVorbisReader::isOpen() const noexcept
{
    return decoder != nullptr;
}

int OggVorbisReader::numChannels() const noexcept
{
    return channels;
}

double OggVorbisReader::sampleRate() const noexcept
{
    return rate;
}

std::int64_t OggVorbisReader::numFrames() const noexcept
{
    return frames;
}

bool OggVorbisReader::read(std::int64_t startFrame,
                           int numFramesToRead,
                           float* const* dest) noexcept
{
    if (!isOpen() || numFramesToRead < 0 || dest == nullptr)
        return false;

    // Frames before 0, then the ones the stream holds, then silence past its end.
    auto lead = 0;

    if (startFrame < 0)
        lead = startFrame <= -std::int64_t {numFramesToRead}
                   ? numFramesToRead
                   : static_cast<int>(-startFrame);

    auto first = startFrame + lead;
    auto count = 0;

    if (first < frames)
        count = static_cast<int>(
            std::min<std::int64_t>(numFramesToRead - lead, frames - first));

    clearFrames(dest, channels, 0, lead);

    auto done = 0;

    if (count > 0 && first != position)
    {
        if (stb_vorbis_seek(decoder->handle, static_cast<unsigned int>(first)) != 0)
            position = first;
        else
            position = -1;
    }

    if (count > 0 && first == position)
    {
        while (done < count)
        {
            auto block = std::min(count - done, scratchFrames);

            for (auto channel = 0; channel < channels; ++channel)
            {
                auto index = static_cast<std::size_t>(channel);
                pointers[index] =
                    dest[channel] != nullptr
                        ? dest[channel] + lead + done
                        : scratch.data() + index * std::size_t {scratchFrames};
            }

            auto got = stb_vorbis_get_samples_float(
                decoder->handle, channels, pointers.data(), block);

            if (got <= 0)
                break;

            done += got;
            position += got;
        }

        // Ended early (a damaged or cut stream): seek before the next read.
        if (done < count)
            position = -1;
    }

    clearFrames(dest, channels, lead + done, numFramesToRead - lead - done);
    return true;
}

void OggVorbisReader::forget() noexcept
{
    decoder.reset();
    std::vector<std::uint8_t>().swap(bytes);
    channels = 0;
    rate = 0.0;
    frames = 0;
    position = 0;
}

} // namespace MakeASound::Files
