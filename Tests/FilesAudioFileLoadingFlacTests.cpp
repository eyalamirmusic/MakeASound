// Tests for Files::loadAudioFile on FLAC (only with MAKEASOUND_BUILD_FLAC), over the
// fixtures in FlacFixture.h.

#include "FilesTestHelpers.h"
#include "FlacFixture.h"

namespace FilesAudioFileLoadingFlacTests
{
using namespace nano;
using namespace FilesTestHelpers;

namespace Fixture = FlacFixture;

namespace
{
auto tFlac = test("Files/Loading/flacFromMemory") = []
{
    check(Files::canLoadFlac());

    auto bytes = Bytes(std::begin(Fixture::stereo16), std::end(Fixture::stereo16));
    auto loaded = Files::loadAudioFile(bytes);

    check(loaded.has_value());

    if (!loaded)
        return;

    check(loaded->sampleRate == 44100.0);
    check(loaded->audio.getNumChannels() == 2);
    check(loaded->audio.getNumSamples() == Fixture::stereo16Frames);

    auto matches = true;

    for (auto channel = 0; channel < loaded->audio.getNumChannels(); ++channel)
    {
        auto* samples = loaded->audio.getChannelPointer(channel);

        for (auto frame = 0; frame < loaded->audio.getNumSamples(); ++frame)
        {
            auto expected = (float) Fixture::stereo16At(channel, frame) / 32768.f;
            matches = matches && samples[frame] == expected;
        }
    }

    check(matches);
};

auto tLimit = test("Files/Loading/aLengthLimitCutsAFlac") = []
{
    auto bytes = Bytes(std::begin(Fixture::stereo16), std::end(Fixture::stereo16));
    auto loaded = Files::loadAudioFile(bytes, 100.0 / 44100.0);
    check(loaded.has_value());

    if (!loaded)
        return;

    check(loaded->numFramesInFile == Fixture::stereo16Frames);
    check(loaded->audio.getNumSamples() == 100);
    check(loaded->audio[1][99] == (float) Fixture::stereo16At(1, 99) / 32768.f);
};
} // namespace
} // namespace FilesAudioFileLoadingFlacTests
