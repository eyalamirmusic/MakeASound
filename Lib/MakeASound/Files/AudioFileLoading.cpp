#include "AudioFileLoading.h"
#include "AiffReader.h"
#include "AudioFileDecoding.h"
#include "FileStreams.h"
#include "MemoryStreams.h"
#include "WavReader.h"

#include <array>

namespace MakeASound::Files
{
namespace
{
bool startsWithFlacMarker(ByteSource& source) noexcept
{
    constexpr auto marker = std::array<std::uint8_t, 4> {'f', 'L', 'a', 'C'};
    auto start = std::array<std::uint8_t, 4> {};
    auto size = static_cast<int>(start.size());
    return source.read(0, {start.data(), size}) == size && start == marker;
}
} // namespace

std::optional<LoadedAudio> loadAudioFile(ByteSource& source, double maxSeconds)
{
    if (startsWithFlacMarker(source))
        return Detail::loadFlac(source, maxSeconds);

    if (auto loaded = Detail::decodeFile<WavReader>(source, maxSeconds))
        return loaded;

    return Detail::decodeFile<AiffReader>(source, maxSeconds);
}

std::optional<LoadedAudio> loadAudioFile(const FilePath& path, double maxSeconds)
{
    auto source = FileSource(path);

    if (!source.isOpen())
        return std::nullopt;

    return loadAudioFile(source, maxSeconds);
}

std::optional<LoadedAudio> loadAudioFile(Span<const std::uint8_t> bytes,
                                         double maxSeconds)
{
    auto source = MemorySource(bytes);
    return loadAudioFile(source, maxSeconds);
}
} // namespace MakeASound::Files
