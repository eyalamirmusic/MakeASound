#include "SampleLoading.h"

namespace MakeASound::MSampler
{

// Built without MAKEASOUND_BUILD_OGG_VORBIS: no decoder, so nothing loads.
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
