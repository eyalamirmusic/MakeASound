#include "SampleLoading.h"
#include "SampleDecoding.h"
#include "../Files/OggVorbisReader.h"

namespace MakeASound::MSampler
{

SamplePtr loadOggVorbis(Files::ByteSource& source)
{
    return Decoding::decode<Files::OggVorbisReader>(source);
}

SamplePtr loadOggVorbis(Span<const std::uint8_t> bytes)
{
    return Decoding::decodeBytes<Files::OggVorbisReader>(bytes);
}

bool canLoadOggVorbis() noexcept
{
    return true;
}

} // namespace MakeASound::MSampler
