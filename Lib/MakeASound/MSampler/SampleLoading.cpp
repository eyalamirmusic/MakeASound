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
using Decoding::toSample;
using Decoding::viewBytes;

bool startsWithOggPage(Span<const std::uint8_t> bytes) noexcept
{
    return bytes.size() >= 4 && bytes[0] == 'O' && bytes[1] == 'g' && bytes[2] == 'g'
           && bytes[3] == 'S';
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

SamplePtr loadFlac(Files::ByteSource& source)
{
    return toSample(Files::Detail::loadFlac(source));
}

SamplePtr loadFlac(Span<const std::uint8_t> bytes)
{
    auto source = Files::MemorySource(bytes);
    return loadFlac(source);
}

SamplePtr loadFlac(const void* data, std::size_t size)
{
    return loadFlac(viewBytes(data, size));
}

bool canLoadFlac() noexcept
{
    return Files::canLoadFlac();
}

SamplePtr loadAudioFile(Span<const std::uint8_t> bytes)
{
    if (startsWithOggPage(bytes))
        return loadOggVorbis(bytes);

    return toSample(Files::loadAudioFile(bytes));
}

SamplePtr loadAudioFile(const void* data, std::size_t size)
{
    return loadAudioFile(viewBytes(data, size));
}

} // namespace MakeASound::MSampler
