#include "SampleLoading.h"
#include "SampleDecoding.h"
#include "../Files/AiffReader.h"
#include "../Files/WavReader.h"

namespace MakeASound::MSampler
{

namespace
{
using Decoding::decode;
using Decoding::decodeBytes;
using Decoding::viewBytes;

bool startsWithOggPage(Span<const std::uint8_t> bytes) noexcept
{
    return bytes.size() >= 4 && bytes[0] == 'O' && bytes[1] == 'g' && bytes[2] == 'g'
           && bytes[3] == 'S';
}

bool startsWithFlacMarker(Span<const std::uint8_t> bytes) noexcept
{
    return bytes.size() >= 4 && bytes[0] == 'f' && bytes[1] == 'L' && bytes[2] == 'a'
           && bytes[3] == 'C';
}
} // namespace

SamplePtr loadWav(Files::ByteSource& source)
{
    return decode<Files::WavReader>(source);
}

SamplePtr loadWav(Span<const std::uint8_t> bytes)
{
    return decodeBytes<Files::WavReader>(bytes);
}

SamplePtr loadWav(const void* data, std::size_t size)
{
    return loadWav(viewBytes(data, size));
}

SamplePtr loadAiff(Files::ByteSource& source)
{
    return decode<Files::AiffReader>(source);
}

SamplePtr loadAiff(Span<const std::uint8_t> bytes)
{
    return decodeBytes<Files::AiffReader>(bytes);
}

SamplePtr loadAiff(const void* data, std::size_t size)
{
    return loadAiff(viewBytes(data, size));
}

SamplePtr loadOggVorbis(const void* data, std::size_t size)
{
    return loadOggVorbis(viewBytes(data, size));
}

SamplePtr loadFlac(const void* data, std::size_t size)
{
    return loadFlac(viewBytes(data, size));
}

SamplePtr loadAudioFile(Span<const std::uint8_t> bytes)
{
    if (startsWithOggPage(bytes))
        return loadOggVorbis(bytes);

    if (startsWithFlacMarker(bytes))
        return loadFlac(bytes);

    if (auto sample = loadWav(bytes))
        return sample;

    return loadAiff(bytes);
}

SamplePtr loadAudioFile(const void* data, std::size_t size)
{
    return loadAudioFile(viewBytes(data, size));
}

} // namespace MakeASound::MSampler
