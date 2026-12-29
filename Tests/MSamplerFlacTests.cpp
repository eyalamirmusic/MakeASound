// Tests for MSampler's FLAC loading (only with MAKEASOUND_BUILD_FLAC): loadFlac's
// overloads on the fixtures in FlacFixture.h, loadAudioFile telling a FLAC stream by
// its first bytes, and what loads nothing.

#include "FilesTestHelpers.h"
#include "FlacFixture.h"

#include <MakeASound/MSampler/MSampler.h>

#include <algorithm>
#include <cstddef>

namespace MSamplerFlacTests
{
using namespace nano;
using namespace FilesTestHelpers;

namespace MS = MakeASound;
namespace MSampler = MS::MSampler;
namespace Fixture = FlacFixture;

namespace
{
MS::Span<const std::uint8_t> stereo16View()
{
    return {Fixture::stereo16, (int) sizeof(Fixture::stereo16)};
}

MS::Span<const std::uint8_t> mono24View()
{
    return {Fixture::mono24, (int) sizeof(Fixture::mono24)};
}

bool hasFormat(const MSampler::SamplePtr& sample,
               int numChannels,
               int numFrames,
               double sampleRate)
{
    return sample != nullptr && sample->getNumChannels() == numChannels
           && sample->getNumFrames() == numFrames
           && sample->getSampleRate() == sampleRate;
}

bool isStereo16(const MSampler::SamplePtr& sample)
{
    if (!hasFormat(sample, 2, Fixture::stereo16Frames, 44100.0))
        return false;

    for (auto channel = 0; channel < 2; ++channel)
        for (auto i = 0; i < Fixture::stereo16Frames; ++i)
            if (sample->getChannel(channel)[i]
                != (float) Fixture::stereo16At(channel, i) / 32768.f)
                return false;

    return true;
}

bool isMono24(const MSampler::SamplePtr& sample)
{
    if (!hasFormat(sample, 1, Fixture::mono24Frames, 48000.0))
        return false;

    for (auto i = 0; i < Fixture::mono24Frames; ++i)
        if (sample->getChannel(0)[i] != (float) Fixture::mono24At(i) / 8388608.f)
            return false;

    return true;
}

auto tCanLoad =
    test("MSampler/Loading/flacIsBuiltIn") = [] { check(MSampler::canLoadFlac()); };

auto tLoadSpan = test("MSampler/Loading/flacDecodesTheWholeFile") = []
{
    check(isStereo16(MSampler::loadFlac(stereo16View())));
    check(isMono24(MSampler::loadFlac(mono24View())));
};

auto tLoadPointer = test("MSampler/Loading/flacFromAPointerAndSize") = []
{
    // The shape an embedded resource comes in.
    const unsigned char* data = Fixture::stereo16;
    auto size = sizeof(Fixture::stereo16);
    check(isStereo16(MSampler::loadFlac(data, size)));
    check(isMono24(MSampler::loadFlac(Fixture::mono24, sizeof(Fixture::mono24))));

    auto source = Files::MemorySource(stereo16View());
    check(isStereo16(MSampler::loadFlac(source)));
};

auto tLoadAudioFile = test("MSampler/Loading/loadAudioFileTellsFlacByItsBytes") = []
{
    check(isStereo16(MSampler::loadAudioFile(stereo16View())));
    check(
        isMono24(MSampler::loadAudioFile(Fixture::mono24, sizeof(Fixture::mono24))));

    // Not a WAV or an AIFF either.
    check(MSampler::loadWav(stereo16View()) == nullptr);
    check(MSampler::loadAiff(stereo16View()) == nullptr);
};

auto tRejects = test("MSampler/Loading/flacLoadsNothingFromGarbage") = []
{
    auto garbage = Bytes(64, 0x42);
    check(MSampler::loadFlac(garbage.data(), garbage.size()) == nullptr);

    auto flacGarbage = Bytes {'f', 'L', 'a', 'C'};
    flacGarbage.resize(200, 0x42);
    check(MSampler::loadFlac(flacGarbage.data(), flacGarbage.size()) == nullptr);
    check(MSampler::loadAudioFile(flacGarbage.data(), flacGarbage.size())
          == nullptr);

    check(MSampler::loadFlac(nullptr, sizeof(Fixture::stereo16)) == nullptr);
    check(MSampler::loadFlac(Fixture::stereo16, 0) == nullptr);

    // A WAV is not a FLAC stream.
    auto options = Files::WavWriterOptions {};
    options.numChannels = 1;
    options.sampleRate = 44100.0;
    auto wav = writeToMemory(options, Channels {{0.25f, -0.25f}});
    check(MSampler::loadFlac(wav.data(), wav.size()) == nullptr);
    check(MSampler::loadAudioFile(wav.data(), wav.size()) != nullptr);
};

// A last-block STREAMINFO and nothing after it: 4096-frame blocks, 44100 Hz,
// 8 channels, 16 bits.
Bytes headerStating(std::uint32_t numFrames)
{
    auto bytes = Bytes(42);
    auto start = Bytes {'f', 'L', 'a', 'C', 0x80, 0, 0, 34, 0x10, 0, 0x10, 0};
    std::copy(start.begin(), start.end(), bytes.begin());

    auto format = Bytes {0x0a, 0xc4, 0x4e, 0xf0};
    std::copy(format.begin(), format.end(), bytes.begin() + 18);

    for (auto i = 0; i < 4; ++i)
        bytes[(std::size_t) (22 + i)] = (std::uint8_t) (numFrames >> (24 - 8 * i));

    return bytes;
}

auto tLyingLength =
    test("MSampler/Loading/flacLoadsNothingFromAHeaderStatingALength") = []
{
    auto header = headerStating(50000000);
    check(MSampler::loadFlac(header.data(), header.size()) == nullptr);
    check(MSampler::loadAudioFile(header.data(), header.size()) == nullptr);
};
} // namespace
} // namespace MSamplerFlacTests
