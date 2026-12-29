// Tests for MSampler's Ogg Vorbis loading (only with MAKEASOUND_BUILD_OGG_VORBIS):
// loadOggVorbis's overloads on the fixture in OggVorbisFixture.h, loadAudioFile
// telling an Ogg stream by its first bytes, and what loads nothing.

#include "FilesTestHelpers.h"
#include "OggVorbisFixture.h"

#include <MakeASound/MSampler/MSampler.h>

#include <cmath>
#include <cstddef>

namespace MSamplerOggVorbisTests
{
using namespace nano;
using namespace FilesTestHelpers;

namespace MS = MakeASound;
namespace MSampler = MS::MSampler;
namespace Fixture = OggVorbisFixture;

namespace
{
MS::Span<const std::uint8_t> fixtureView()
{
    return {Fixture::toneOgg, (int) sizeof(Fixture::toneOgg)};
}

// The fixture's format, and its left channel close to the tone it was encoded
// from.
bool isTheFixture(const MSampler::SamplePtr& sample)
{
    if (sample == nullptr || sample->getNumChannels() != Fixture::numChannels
        || sample->getNumFrames() != Fixture::numFrames
        || sample->getSampleRate() != Fixture::sampleRate)
        return false;

    auto sum = 0.0;

    for (auto i = 0; i < Fixture::numFrames; ++i)
    {
        auto error = sample->getChannel(0)[i] - Fixture::leftAt(i);
        sum += (double) error * error;
    }

    return std::sqrt(sum / Fixture::numFrames) < 0.05;
}

auto tCanLoad = test("MSampler/Loading/oggVorbisIsBuiltIn") = []
{
    check(MSampler::canLoadOggVorbis());
};

auto tLoadSpan = test("MSampler/Loading/oggVorbisDecodesTheWholeFile") = []
{
    check(isTheFixture(MSampler::loadOggVorbis(fixtureView())));
};

auto tLoadPointer = test("MSampler/Loading/oggVorbisFromAPointerAndSize") = []
{
    // The shape an embedded resource comes in.
    const unsigned char* data = Fixture::toneOgg;
    auto size = sizeof(Fixture::toneOgg);
    check(isTheFixture(MSampler::loadOggVorbis(data, size)));

    auto source = Files::MemorySource(fixtureView());
    check(isTheFixture(MSampler::loadOggVorbis(source)));
};

auto tLoadAudioFile = test("MSampler/Loading/loadAudioFileTellsOggByItsBytes") = []
{
    check(isTheFixture(MSampler::loadAudioFile(fixtureView())));
    check(isTheFixture(
        MSampler::loadAudioFile(Fixture::toneOgg, sizeof(Fixture::toneOgg))));

    // Not a WAV or an AIFF either.
    check(MSampler::loadWav(fixtureView()) == nullptr);
    check(MSampler::loadAiff(fixtureView()) == nullptr);
};

auto tRejects = test("MSampler/Loading/oggVorbisLoadsNothingFromGarbage") = []
{
    auto garbage = Bytes(64, 0x42);
    check(MSampler::loadOggVorbis(garbage.data(), garbage.size()) == nullptr);

    auto oggGarbage = Bytes {'O', 'g', 'g', 'S'};
    oggGarbage.resize(200, 0x42);
    check(MSampler::loadOggVorbis(oggGarbage.data(), oggGarbage.size()) == nullptr);
    check(MSampler::loadAudioFile(oggGarbage.data(), oggGarbage.size()) == nullptr);

    check(MSampler::loadOggVorbis(nullptr, sizeof(Fixture::toneOgg)) == nullptr);
    check(MSampler::loadOggVorbis(Fixture::toneOgg, 0) == nullptr);

    // A WAV is not an Ogg Vorbis stream.
    auto options = Files::WavWriterOptions {};
    options.numChannels = 1;
    options.sampleRate = 44100.0;
    auto wav = writeToMemory(options, Channels {{0.25f, -0.25f}});
    check(MSampler::loadOggVorbis(wav.data(), wav.size()) == nullptr);
    check(MSampler::loadAudioFile(wav.data(), wav.size()) != nullptr);
};
} // namespace
} // namespace MSamplerOggVorbisTests
