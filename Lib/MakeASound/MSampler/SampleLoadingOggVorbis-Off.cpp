#include "SampleLoading.h"

namespace MakeASound::MSampler
{

SamplePtr loadOggVorbis(Files::ByteSource&)
{
    return nullptr;
}

SamplePtr loadOggVorbis(Span<const std::uint8_t>)
{
    return nullptr;
}

bool canLoadOggVorbis() noexcept
{
    return false;
}

} // namespace MakeASound::MSampler
