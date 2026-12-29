// Tests for MSampler: MessageThreadPtr, Sample and its loaders, SampleVoice, and
// the Mixer rendered offline through render() and process(): one-shots, looping
// music, pause and resume, the voice limit, volumes, channel mapping, resampling,
// sample lifetime (freed on the message thread, pumped as eacp's loop) and the
// audio thread's allocations.

#include "FilesTestHelpers.h"

#include <MakeASound/MSampler/MSampler.h>
#include <MakeASound/Common/Math.h>

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Threads/ThreadUtils.h>
#include <eacp/Core/Utils/Time.h>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <thread>

namespace MSamplerTests
{
using namespace nano;
using namespace FilesTestHelpers;

namespace MS = MakeASound;
namespace MSampler = MS::MSampler;

using MSampler::Mixer;
using MSampler::MixerOptions;
using MSampler::SamplePtr;
using MSampler::VoiceStealing;

namespace
{
constexpr auto deviceRate = 48000.0;
constexpr auto blockSize = 256;

SamplePtr
    makeTestSample(int channels,
                   int frames,
                   double rate,
                   const std::function<float(int channel, int frame)>& value)
{
    auto audio = MS::Buffer(channels, frames);

    for (auto channel = 0; channel < channels; ++channel)
        for (auto frame = 0; frame < frames; ++frame)
            audio[channel][frame] = value(channel, frame);

    return MSampler::makeSample(std::move(audio), rate);
}

SamplePtr constantSample(float level, int frames, double rate = deviceRate)
{
    return makeTestSample(1, frames, rate, [level](int, int) { return level; });
}

// Frame i holds the value i, so the output names the frame it was read from.
SamplePtr rampSample(int frames, double rate = deviceRate)
{
    return makeTestSample(
        1, frames, rate, [](int, int frame) { return static_cast<float>(frame); });
}

bool near(float a, float b, float tolerance = 1e-5f)
{
    return std::abs(a - b) <= tolerance;
}

void prepare(Mixer& mixer, int channels = 2, int maxBlock = blockSize)
{
    auto spec = MS::ProcessSpec {};
    spec.sampleRate = deviceRate;
    spec.maxBlockSize = maxBlock;
    spec.layout = MS::BusLayout::stereoOut(channels);
    mixer.prepare(spec);
}

// Renders numSamples frames in blocks of blockSizeToUse into one buffer.
struct Rendered
{
    std::vector<std::vector<float>> channels;

    float at(int channel, int frame) const
    {
        return channels[static_cast<std::size_t>(channel)]
                       [static_cast<std::size_t>(frame)];
    }

    int size() const { return static_cast<int>(channels.front().size()); }
};

Rendered render(Mixer& mixer,
                int numSamples,
                int channels = 2,
                int blockSizeToUse = blockSize)
{
    auto out = Rendered {};
    out.channels.assign(static_cast<std::size_t>(channels), {});
    auto block = MS::Buffer(channels, blockSizeToUse);

    for (auto start = 0; start < numSamples; start += blockSizeToUse)
    {
        auto count = std::min(blockSizeToUse, numSamples - start);
        auto view = block.getSubBuffer(0, count);
        view.fill(123.f); // render() must overwrite, not add
        mixer.render(view);

        for (auto channel = 0; channel < channels; ++channel)
            for (auto i = 0; i < count; ++i)
                out.channels[static_cast<std::size_t>(channel)].push_back(
                    view[channel][i]);
    }

    return out;
}

// --- Sample ------------------------------------------------------------------

auto tSampleShape = test("MSampler/Sample/holdsItsShapeAndRate") = []
{
    auto sample = constantSample(0.5f, 441, 44100.0);
    check(sample != nullptr);
    check(sample->getNumChannels() == 1);
    check(sample->getNumFrames() == 441);
    check(sample->getSampleRate() == 44100.0);
    check(near(static_cast<float>(sample->getLengthSeconds()), 0.01f));
    check(sample->getChannel(0)[440] == 0.5f);

    check(MSampler::makeSample(MS::Buffer(), 44100.0) == nullptr);
    check(MSampler::makeSample(MS::Buffer(1, 10), 0.0) == nullptr);
};

auto tSampleCopiesReferringBuffer = test("MSampler/Sample/copiesAReferringBuffer") = []
{
    auto storage = std::vector<float>(8, 0.25f);
    float* table[] = {storage.data()};
    auto sample = MSampler::makeSample(MS::Buffer(table, 1, 8), 48000.0);
    storage.assign(8, 0.f);

    check(sample != nullptr && sample->getAudio().isOwning());
    check(sample->getChannel(0)[3] == 0.25f);
};

// --- Loading -----------------------------------------------------------------

Bytes writeWav(int channels, double rate, Files::BitDepth depth, const Channels& data)
{
    auto options = Files::WavWriterOptions {};
    options.numChannels = channels;
    options.sampleRate = rate;
    options.bitDepth = depth;
    return writeToMemory(options, data);
}

MS::Span<const std::uint8_t> viewOf(const Bytes& bytes)
{
    return {bytes.data(), static_cast<int>(bytes.size())};
}

auto tLoadWavMono16 = test("MSampler/Loading/wav16BitMonoRoundTrips") = []
{
    auto values = std::vector<float>(1000);

    for (auto i = 0; i < 1000; ++i)
        values[static_cast<std::size_t>(i)] = 0.8f * std::sin(0.05f * (float) i);

    auto bytes = writeWav(1, 44100.0, Files::BitDepth::pcm16, Channels {values});
    auto sample = MSampler::loadWav(viewOf(bytes));

    check(sample != nullptr);
    check(sample->getNumChannels() == 1);
    check(sample->getNumFrames() == 1000);
    check(sample->getSampleRate() == 44100.0);

    auto worst = 0.f;

    for (auto i = 0; i < 1000; ++i)
        worst = std::max(worst,
                         std::abs(sample->getChannel(0)[i]
                                  - values[static_cast<std::size_t>(i)]));

    check(worst <= 1.f / 32768.f);
};

auto tLoadWavStereo = test("MSampler/Loading/wavStereoKeepsChannelsApart") = []
{
    auto left = std::vector<float>(300, 0.5f);
    auto right = std::vector<float>(300, -0.25f);
    auto bytes = writeWav(2, 48000.0, Files::BitDepth::float32, Channels {left, right});
    auto sample = MSampler::loadAudioFile(viewOf(bytes));

    check(sample != nullptr);
    check(sample->getNumChannels() == 2 && sample->getNumFrames() == 300);
    check(sample->getChannel(0)[299] == 0.5f);
    check(sample->getChannel(1)[0] == -0.25f);
};

Bytes writeAiff(int channels,
                double rate,
                Files::BitDepth depth,
                bool littleEndian,
                const Channels& data)
{
    auto options = Files::AiffWriterOptions {};
    options.numChannels = channels;
    options.sampleRate = rate;
    options.bitDepth = depth;
    options.littleEndian = littleEndian;
    return writeToMemory(options, data);
}

auto tLoadAiff = test("MSampler/Loading/aiffRoundTrips") = []
{
    auto left = std::vector<float>(700);
    auto right = std::vector<float>(700);

    for (auto i = 0; i < 700; ++i)
    {
        left[static_cast<std::size_t>(i)] = 0.7f * std::sin(0.03f * (float) i);
        right[static_cast<std::size_t>(i)] = -0.4f * std::cos(0.07f * (float) i);
    }

    // Float AIFF-C: bit for bit, through loadAiff and loadAudioFile.
    auto floats = writeAiff(
        2, 44100.5, Files::BitDepth::float32, false, Channels {left, right});
    check(MSampler::loadWav(viewOf(floats)) == nullptr);

    for (auto& sample: {MSampler::loadAiff(viewOf(floats)),
                        MSampler::loadAudioFile(viewOf(floats))})
    {
        check(sample != nullptr);

        if (sample == nullptr)
            continue;

        check(sample->getNumChannels() == 2);
        check(sample->getNumFrames() == 700);
        check(sample->getSampleRate() == 44100.5);

        for (auto i = 0; i < 700; ++i)
        {
            check(sample->getChannel(0)[i] == left[static_cast<std::size_t>(i)]);
            check(sample->getChannel(1)[i] == right[static_cast<std::size_t>(i)]);
        }
    }

    // 16-bit, big-endian AIFF and little-endian AIFF-C: within one step.
    for (auto littleEndian: {false, true})
    {
        auto pcm = writeAiff(
            1, 48000.0, Files::BitDepth::pcm16, littleEndian, Channels {left});
        auto sample = MSampler::loadAiff(pcm.data(), pcm.size());
        check(sample != nullptr);

        if (sample == nullptr)
            continue;

        check(sample->getNumChannels() == 1 && sample->getNumFrames() == 700);
        check(sample->getSampleRate() == 48000.0);

        auto worst = 0.f;

        for (auto i = 0; i < 700; ++i)
            worst = std::max(worst,
                             std::abs(sample->getChannel(0)[i]
                                      - left[static_cast<std::size_t>(i)]));

        check(worst <= 1.f / 32768.f);
    }
};

auto tLoadRejectsGarbage = test("MSampler/Loading/garbageAndEmptyFilesLoadNothing") = []
{
    auto garbage = Bytes(64, 0x42);
    check(MSampler::loadWav(viewOf(garbage)) == nullptr);
    check(MSampler::loadAudioFile(viewOf(garbage)) == nullptr);

    auto empty = writeWav(1, 44100.0, Files::BitDepth::pcm16, Channels(1));
    check(!empty.empty());
    check(MSampler::loadWav(viewOf(empty)) == nullptr);
};

auto tLoadRawPointer = test("MSampler/Loading/wavFromAPointerAndSizeRoundTrips") = []
{
    auto values = std::vector<float>(500);

    for (auto i = 0; i < 500; ++i)
        values[static_cast<std::size_t>(i)] = 0.5f * std::sin(0.1f * (float) i);

    auto bytes = writeWav(1, 22050.0, Files::BitDepth::float32, Channels {values});

    // The shape an embedded resource comes in: unsigned chars and an int size.
    const unsigned char* data = bytes.data();
    auto size = static_cast<int>(bytes.size());

    auto sample = MSampler::loadWav(data, size);
    check(sample != nullptr);

    if (sample == nullptr)
        return;

    check(sample->getNumChannels() == 1);
    check(sample->getNumFrames() == 500);
    check(sample->getSampleRate() == 22050.0);

    for (auto i = 0; i < 500; ++i)
        check(sample->getChannel(0)[i] == values[static_cast<std::size_t>(i)]);

    auto any = MSampler::loadAudioFile(data, size);
    check(any != nullptr && any->getNumFrames() == 500);

    // A WAV is not an AIFF.
    check(MSampler::loadAiff(data, size) == nullptr);
};

auto tLoadRawRejects = test("MSampler/Loading/aBadPointerOrSizeLoadsNothing") = []
{
    auto garbage = Bytes(64, 0x42);
    check(MSampler::loadWav(garbage.data(), garbage.size()) == nullptr);
    check(MSampler::loadAiff(garbage.data(), garbage.size()) == nullptr);
    check(MSampler::loadAudioFile(garbage.data(), garbage.size()) == nullptr);

    auto bytes = writeWav(1, 44100.0, Files::BitDepth::pcm16, Channels {{0.25f}});
    check(MSampler::loadWav(bytes.data(), bytes.size()) != nullptr);

    // No pointer, no bytes, or more than a Span can view.
    check(MSampler::loadWav(nullptr, bytes.size()) == nullptr);
    check(MSampler::loadAudioFile(nullptr, 0) == nullptr);
    check(MSampler::loadWav(bytes.data(), 0) == nullptr);

    auto tooBig =
        static_cast<std::size_t>(std::numeric_limits<int>::max()) + std::size_t {1};
    check(MSampler::loadWav(bytes.data(), tooBig) == nullptr);
    check(MSampler::loadAiff(bytes.data(), tooBig) == nullptr);
    check(MSampler::loadAudioFile(bytes.data(), tooBig) == nullptr);
};

// --- Mixer -------------------------------------------------------------------

auto tUnprepared = test("MSampler/Mixer/rendersSilenceBeforePrepare") = []
{
    auto mixer = Mixer();
    check(mixer.play(constantSample(1.f, 100)));

    auto out = render(mixer, 64);
    check(out.at(0, 0) == 0.f && out.at(1, 63) == 0.f);

    // The command waited for prepare().
    prepare(mixer);
    out = render(mixer, 64);
    check(out.at(0, 0) == 1.f);
};

auto tOneShot = test("MSampler/Mixer/oneShotPlaysOnceAndEnds") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    auto sample = constantSample(0.5f, 100);

    // Ours and the reaper's, then the queued command's.
    check(sample.use_count() == 2);
    check(mixer.play(sample));
    check(sample.use_count() == 3);

    auto out = render(mixer, 512);

    for (auto i = 0; i < 100; ++i)
        check(out.at(0, i) == 0.5f && out.at(1, i) == 0.5f);

    for (auto i = 100; i < 512; ++i)
        check(out.at(0, i) == 0.f && out.at(1, i) == 0.f);

    // The ended voice let go of it; neither the queue nor a voice still holds it.
    check(mixer.getNumActiveSounds() == 0);
    check(sample.use_count() == 2);
};

auto tSoundVolume = test("MSampler/Mixer/playVolumeScalesTheSound") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.play(constantSample(0.5f, 100), 0.5f));
    check(mixer.play(constantSample(0.5f, 100), 0.25f));

    auto out = render(mixer, 64);
    check(near(out.at(0, 10), 0.25f + 0.125f));
};

auto tMusicLoops = test("MSampler/Mixer/musicLoopsSeamlessly") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.playMusic(rampSample(100)));

    auto out = render(mixer, 1000);

    for (auto i = 0; i < 1000; ++i)
        check(out.at(0, i) == static_cast<float>(i % 100));

    check(mixer.isMusicPlaying());
};

auto tBigBlocks = test("MSampler/Mixer/blocksPastMaxBlockSizeRenderInPieces") = []
{
    auto mixer = Mixer();
    prepare(mixer, 2, 64);
    check(mixer.playMusic(rampSample(100)));

    auto out = render(mixer, 1000, 2, 300);

    for (auto i = 0; i < 1000; ++i)
        check(out.at(1, i) == static_cast<float>(i % 100));
};

auto tMusicOneShot = test("MSampler/Mixer/unloopedMusicEnds") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.playMusic(constantSample(1.f, 100), false));
    check(mixer.isMusicPlaying());

    auto out = render(mixer, 512);
    check(out.at(0, 99) == 1.f && out.at(0, 100) == 0.f);
    check(!mixer.isMusicPlaying());
    check(!mixer.pauseMusic());
};

auto tPauseResume = test("MSampler/Mixer/pauseHoldsThePositionAndResumeContinues") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.playMusic(rampSample(100000)));

    auto before = render(mixer, 256);
    check(before.at(0, 255) == 255.f);

    check(mixer.pauseMusic());
    check(mixer.isMusicPaused() && mixer.isMusicPlaying());

    // Fades over 5 ms (240 samples), then silence.
    auto paused = render(mixer, 1024);
    check(paused.at(0, 0) > 0.f);

    for (auto i = 300; i < 1024; ++i)
        check(paused.at(0, i) == 0.f);

    // The fade never jumps: each step is at most the ramp's own slope plus 1/240.
    for (auto i = 1; i < 240; ++i)
        check(paused.at(0, i) <= paused.at(0, i - 1) + 2.f);

    check(mixer.resumeMusic());
    check(!mixer.isMusicPaused());

    auto resumed = render(mixer, 1024);

    // Fades back in and reads on from where the pause landed, not from 0.
    check(resumed.at(0, 0) < 256.f + 241.f);
    auto settled = resumed.at(0, 500);
    check(settled > 256.f + 200.f && settled < 256.f + 1000.f);

    for (auto i = 301; i < 1024; ++i)
        check(resumed.at(0, i) == resumed.at(0, i - 1) + 1.f);
};

auto tStopMusic = test("MSampler/Mixer/stopMusicFadesOut") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    auto music = constantSample(1.f, 10000);
    check(mixer.playMusic(music));
    render(mixer, 256);
    check(music.use_count() == 3);

    check(mixer.stopMusic());
    check(!mixer.isMusicPlaying());

    auto out = render(mixer, 512);
    check(out.at(0, 0) > 0.9f);
    check(out.at(0, 120) > 0.f && out.at(0, 120) < 1.f);
    check(out.at(0, 300) == 0.f);

    // The faded-out voice dropped it.
    check(music.use_count() == 2);
};

auto tReplaceMusic = test("MSampler/Mixer/newMusicReplacesTheOld") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.playMusic(constantSample(0.25f, 10000)));
    render(mixer, 256);

    check(mixer.playMusic(constantSample(0.5f, 10000)));
    auto out = render(mixer, 512);

    // Both while the old one fades, then only the new one.
    check(out.at(0, 0) > 0.5f);
    check(out.at(0, 400) == 0.5f);
    check(mixer.isMusicPlaying());
};

void fillVoices(Mixer& mixer)
{
    check(mixer.play(constantSample(0.1f, 100000)));
    render(mixer, 64);
    check(mixer.play(constantSample(0.2f, 100000)));
    render(mixer, 64);
    check(mixer.play(constantSample(0.4f, 100000)));
}

auto tStealOldest = test("MSampler/Mixer/fullPoolStealsTheOldestVoice") = []
{
    auto options = MixerOptions {};
    options.numSoundVoices = 2;
    auto mixer = Mixer(options);
    prepare(mixer);
    check(mixer.getNumSoundVoices() == 2);

    fillVoices(mixer);
    auto out = render(mixer, 1024);

    // 0.1 fades out under 0.2 + 0.4.
    check(out.at(0, 0) > 0.6f);
    check(near(out.at(0, 1000), 0.6f));
    check(mixer.getNumActiveSounds() == 2);
};

auto tStealNone = test("MSampler/Mixer/fullPoolWithoutStealingDropsTheNewSound") = []
{
    auto options = MixerOptions {};
    options.numSoundVoices = 2;
    options.stealing = VoiceStealing::None;
    auto mixer = Mixer(options);
    prepare(mixer);

    fillVoices(mixer);
    auto out = render(mixer, 1024);
    check(near(out.at(0, 0), 0.3f) && near(out.at(0, 1000), 0.3f));

    // A dropped sound lets go of its sample at once.
    auto dropped = constantSample(0.8f, 100000);
    check(mixer.play(dropped));
    render(mixer, 64);
    check(dropped.use_count() == 2);
};

auto tStopAll = test("MSampler/Mixer/stopAllSilencesEverything") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.playMusic(constantSample(0.5f, 100000)));

    for (auto i = 0; i < 8; ++i)
        check(mixer.play(constantSample(0.05f, 100000)));

    render(mixer, 256);
    check(mixer.getNumActiveSounds() == 8);

    check(mixer.stopAllSounds());
    auto out = render(mixer, 512);
    check(near(out.at(0, 500), 0.5f));
    check(mixer.getNumActiveSounds() == 0);

    check(mixer.stopAll());
    out = render(mixer, 512);
    check(out.at(0, 500) == 0.f);
    check(!mixer.isMusicPlaying());
};

auto tVolumes = test("MSampler/Mixer/volumesGlideToTheirTargets") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.playMusic(constantSample(1.f, 100000)));
    check(mixer.play(constantSample(1.f, 100000)));
    render(mixer, 256);

    check(mixer.setMasterVolume(0.5f));
    check(mixer.setMusicVolume(0.5f));
    check(mixer.setSoundVolume(0.f));
    check(mixer.getMasterVolume() == 0.5f && mixer.getMusicVolume() == 0.5f);
    check(mixer.getSoundVolume() == 0.f);

    auto out = render(mixer, 4800);

    // No step: the first sample is still near the old 2.0, and every move is a
    // small fraction of the 1.75 drop a jump would make.
    check(out.at(0, 0) > 1.9f);

    for (auto i = 1; i < out.size(); ++i)
        check(std::abs(out.at(0, i) - out.at(0, i - 1)) < 0.05f);

    check(near(out.at(0, 4799), 0.25f, 1e-4f));
    check(near(out.at(1, 4799), 0.25f, 1e-4f));
};

auto tStereoPassthrough = test("MSampler/Mixer/stereoPassesThroughAndMonoUpmixes") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.play(makeTestSample(
        2, 100, deviceRate, [](int c, int) { return c == 0 ? 0.3f : -0.2f; })));
    check(mixer.play(constantSample(0.1f, 100)));

    auto out = render(mixer, 64);
    check(near(out.at(0, 10), 0.4f) && near(out.at(1, 10), -0.1f));
};

auto tMonoOutput = test("MSampler/Mixer/monoOutputAveragesTheChannels") = []
{
    auto mixer = Mixer();
    prepare(mixer, 1);
    check(mixer.play(makeTestSample(
        2, 100, deviceRate, [](int c, int) { return c == 0 ? 0.4f : 0.2f; })));

    auto out = render(mixer, 64, 1);
    check(near(out.at(0, 10), 0.3f));
};

auto tWideOutput = test("MSampler/Mixer/wideOutputGetsMonoOnTheFirstPair") = []
{
    auto mixer = Mixer();
    prepare(mixer, 4);
    check(mixer.play(constantSample(0.5f, 100)));

    // Long enough for the 100 frames to end before the next play.
    auto out = render(mixer, 128, 4);
    check(out.at(0, 10) == 0.5f && out.at(1, 10) == 0.5f);
    check(out.at(2, 10) == 0.f && out.at(3, 10) == 0.f);

    // More channels than prepared: the extra ones are silent.
    check(mixer.play(constantSample(0.5f, 100)));
    out = render(mixer, 64, 6);
    check(out.at(0, 10) == 0.5f && out.at(5, 10) == 0.f);
};

auto tResampleLength = test("MSampler/Mixer/resampledOneShotLastsAsLong") = []
{
    auto mixer = Mixer();
    prepare(mixer);

    // 0.1 s at 44.1 kHz is 4800 frames at 48 kHz.
    check(mixer.play(constantSample(1.f, 4410, 44100.0)));
    auto out = render(mixer, 6000);

    auto sounding = 0;

    for (auto i = 0; i < out.size(); ++i)
        sounding += out.at(0, i) != 0.f ? 1 : 0;

    check(sounding >= 4799 && sounding <= 4801);
    check(out.at(0, 4700) == 1.f);
};

auto tResampleSine = test("MSampler/Mixer/resampledSineKeepsItsPitch") = []
{
    constexpr auto frequency = 441.0;
    constexpr auto twoPi = MS::Math::twoPi<double>;

    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.playMusic(makeTestSample(
        1,
        44100,
        44100.0,
        [=](int, int frame)
        { return static_cast<float>(std::sin(twoPi * frequency * frame / 44100.0)); })));

    auto out = render(mixer, 9600);
    auto worst = 0.f;

    for (auto i = 0; i < out.size(); ++i)
    {
        auto expected = static_cast<float>(std::sin(twoPi * frequency * i / deviceRate));
        worst = std::max(worst, std::abs(out.at(0, i) - expected));
    }

    check(worst < 2e-3f);
};

// --- MessageThreadPtr ----------------------------------------------------------

// Pumps the message loop on this (the main, so the message) thread, as Plug's
// MessageThreadPtr tests do, until ready() or five seconds pass.
bool pumpUntil(const std::function<bool()>& ready)
{
    return eacp::Threads::runEventLoopUntil(ready, eacp::Time::MS {5000});
}

// Runs fn on a thread of its own and waits for it, or right here on the web,
// which has no threads: the reaper's reference keeps the drop from freeing
// anything either way.
void runElsewhere(const std::function<void()>& fn)
{
    if (!eacp::Platform::hasThreads())
    {
        fn();
        return;
    }

    auto thread = std::thread(fn);
    thread.join();
}

void drainReaper()
{
    while (MSampler::reapMessageThreadPtrsNow() > 0)
    {
    }
}

struct Teardown
{
    std::atomic<bool> destroyed {false};
    std::atomic<bool> onMessageThread {false};
};

struct Tracked
{
    explicit Tracked(Teardown& teardownToUse)
        : teardown(teardownToUse)
    {
    }

    ~Tracked()
    {
        teardown.onMessageThread = eacp::Threads::isMainThread();
        teardown.destroyed = true;
    }

    Teardown& teardown;
};

auto tPtrFreedOnMessageThread =
    test("MSampler/MessageThreadPtr/lastDropElsewhereFreesOnTheMessageThread") = []
{
    check(eacp::Threads::isMainThread());

    auto teardown = Teardown();
    auto ptr = MSampler::makeMessageThreadPtr<Tracked>(teardown);
    auto audioCopy = ptr;

    // The caller's thread and an audio thread both let go; neither frees it.
    runElsewhere([&ptr] { ptr.reset(); });
    runElsewhere([&audioCopy] { audioCopy.reset(); });

    check(!teardown.destroyed);

    // A reaper pass frees it on the message thread.
    check(pumpUntil([&] { return teardown.destroyed.load(); }));
    check(teardown.onMessageThread);
};

auto tPtrKeptWhileOwned = test("MSampler/MessageThreadPtr/reapKeepsOwnedObjects") = []
{
    drainReaper();

    auto teardown = Teardown();
    auto ptr = MSampler::makeMessageThreadPtr<Tracked>(teardown);

    check(MSampler::reapMessageThreadPtrsNow() == 0);
    check(!teardown.destroyed);

    ptr.reset();
    check(!teardown.destroyed);
    check(MSampler::reapMessageThreadPtrsNow() == 1);
    check(teardown.destroyed && teardown.onMessageThread);
};

auto tLifetime = test("MSampler/Mixer/samplesAreFreedOnTheMessageThread") = []
{
    auto mixer = Mixer();
    prepare(mixer);

    // Made on the message thread, as the game loads it.
    auto sample = constantSample(1.f, 100);
    auto watch = std::weak_ptr<const MSampler::Sample>(sample);

    // A game thread plays it and drops its own reference at once.
    auto played = false;
    runElsewhere([&] { played = mixer.play(std::move(sample)); });
    check(played);
    check(sample == nullptr);
    check(!watch.expired());

    // An audio thread plays it to its end, and the voice drops it there.
    runElsewhere([&mixer] { render(mixer, 512); });
    check(mixer.getNumActiveSounds() == 0);

    // Only the reaper holds it now; it goes once the message thread runs.
    check(!watch.expired());
    check(pumpUntil([&] { return watch.expired(); }));
};

auto tQueueFull = test("MSampler/Mixer/playsFailWhenTheQueueIsFull") = []
{
    auto mixer = Mixer();
    auto sample = constantSample(1.f, 10);
    auto accepted = 0;

    for (auto i = 0; i < Mixer::commandQueueSize + 10; ++i)
        accepted += mixer.play(sample) ? 1 : 0;

    check(accepted == Mixer::commandQueueSize);

    // Once the audio thread drains and the voices end, plays succeed again.
    prepare(mixer);
    render(mixer, 1024);
    check(mixer.play(sample));
};

auto tProcess = test("MSampler/Mixer/processRendersIntoTheMainOutput") = []
{
    auto mixer = Mixer();
    prepare(mixer);
    check(mixer.play(constantSample(0.5f, 100)));

    auto storage = MS::Buffer(2, blockSize);
    storage.fill(9.f);
    auto context = MS::ProcessContext {};
    context.prepare(mixer.getBusLayout());
    context.outputs[0].referTo(storage.getChannelPointers(), 2, blockSize);
    mixer.process(context);

    check(storage[0][0] == 0.5f && storage[1][99] == 0.5f);
    check(storage[0][100] == 0.f);
};

auto tNoAllocations = test("MSampler/Mixer/audioThreadNeverAllocates") = []
{
    auto options = MixerOptions {};
    options.numSoundVoices = 4;
    auto mixer = Mixer(options);
    prepare(mixer);

    auto music = rampSample(1000, 44100.0);
    auto other = constantSample(0.5f, 2000);
    auto stereo = makeTestSample(2, 3000, 44100.0, [](int, int) { return 0.1f; });
    auto block = MS::Buffer(2, blockSize);

    auto stats = allocationsIn(
        [&]
        {
            // The control side's calls too: the queue is fixed-size, and a
            // SamplePtr copy is only a reference count.
            mixer.playMusic(music);

            for (auto i = 0; i < 6; ++i)
                mixer.play(i % 2 == 0 ? other : stereo, 0.5f);

            mixer.setMasterVolume(0.7f);

            for (auto i = 0; i < 20; ++i)
            {
                mixer.render(block);

                if (i == 5)
                    mixer.pauseMusic();

                if (i == 8)
                    mixer.resumeMusic();

                if (i == 10)
                    mixer.playMusic(other, false);

                if (i == 12)
                    mixer.stopAll();
            }
        });

    check(stats.count == 0);

    // Every voice and queue slot has let go: only ours and the reaper's are left.
    check(music.use_count() == 2);
    check(other.use_count() == 2);
    check(stereo.use_count() == 2);
};

} // namespace
} // namespace MSamplerTests
