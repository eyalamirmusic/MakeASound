#include "AudioFileLoading.h"
#include "AudioFileDecoding.h"

namespace MakeASound::Files
{
std::optional<LoadedAudio> Detail::loadFlac(ByteSource&, double)
{
    return std::nullopt;
}

bool canLoadFlac() noexcept
{
    return false;
}
} // namespace MakeASound::Files
