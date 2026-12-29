#include "AudioFileLoading.h"
#include "AudioFileDecoding.h"
#include "FlacReader.h"

namespace MakeASound::Files
{
std::optional<LoadedAudio> Detail::loadFlac(ByteSource& source, double maxSeconds)
{
    return decodeFile<FlacReader>(source, maxSeconds);
}

bool canLoadFlac() noexcept
{
    return true;
}
} // namespace MakeASound::Files
