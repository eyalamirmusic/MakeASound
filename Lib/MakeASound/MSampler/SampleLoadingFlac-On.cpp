#include "SampleLoading.h"
#include "SampleDecoding.h"
#include "../Files/FlacReader.h"

namespace MakeASound::MSampler
{

SamplePtr loadFlac(Files::ByteSource& source)
{
    return Decoding::decode<Files::FlacReader>(source);
}

SamplePtr loadFlac(Span<const std::uint8_t> bytes)
{
    return Decoding::decodeBytes<Files::FlacReader>(bytes);
}

bool canLoadFlac() noexcept
{
    return true;
}

} // namespace MakeASound::MSampler
