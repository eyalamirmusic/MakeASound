// Tests for MSampler::Player, the Mixer on the default output device. They run on
// any machine: where there is an output device the stream really opens (playing
// silence), and where there is none start() fails and every case checks that the
// Player is left stopped and usable. The restart path is driven without a device
// by handing the Engine a block at another rate, as a re-opened device would.
// Built into MSamplerTests only where MSamplerPlayer exists (the device library).

#include <MakeASound/MSampler/MSampler.h>
#include <MakeASound/MSampler/Player.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Utils/Time.h>

#include <functional>
#include <vector>

namespace MSamplerPlayerTests
{
using namespace nano;

namespace MS = MakeASound;
namespace MSampler = MS::MSampler;

using MS::Error;
using MSampler::Player;

namespace
{
constexpr auto fakeBlock = 256;

MSampler::SamplePtr constantSample(float level, int frames, double rate = 48000.0)
{
    auto audio = MS::Buffer(1, frames);
    audio.fill(level);
    return MSampler::makeSample(std::move(audio), rate);
}

// Whatever start() returned, the Player agrees with it, and the Mixer was
// prepared for a stereo output either way: the Engine prepares before it opens.
void checkStarted(Player& player, Error error)
{
    check(player.isRunning() == (error == Error::NoError));
    check(!player.getEngine().hasMidi());

    auto& spec = player.getEngine().getSpec();
    check(spec.sampleRate > 0.0);
    check(spec.maxBlockSize > 0);
    check(spec.layout == MS::BusLayout::stereoOut());
}

// A stereo device block, as a backend would hand the Engine one.
struct FakeBlock
{
    MS::AudioCallbackInfo info(int rate)
    {
        auto result = MS::AudioCallbackInfo {};
        result.numOutputs = 2;
        result.outputChannels = table.data();
        result.numSamples = fakeBlock;
        result.sampleRate = rate;
        result.maxBlockSize = fakeBlock;
        return result;
    }

    bool isSilent() const
    {
        for (auto& channel: channels)
            for (auto value: channel)
                if (value != 0.f)
                    return false;

        return true;
    }

    std::vector<std::vector<float>> channels {
        std::vector<float>(fakeBlock, 1.f), std::vector<float>(fakeBlock, 1.f)};
    std::vector<float*> table {channels[0].data(), channels[1].data()};
};

// A rate the Engine is not prepared for.
int otherRateThan(double rate)
{
    return rate == 44100.0 ? 32000 : 44100;
}

auto tLifecycle = test("MSampler/Player/startPlayStop") = []
{
    auto player = Player();
    check(!player.isRunning());

    auto error = player.start();
    checkStarted(player, error);

    // Silence, so a machine with speakers hears nothing.
    check(player.getMixer().play(constantSample(0.f, 4800)));
    check(player.getMixer().playMusic(constantSample(0.f, 4800)));

    player.stop();
    check(!player.isRunning());
    check(!player.getDevices().isRunning());

    // And again, at a rate of its choosing.
    error = player.start(44100);
    checkStarted(player, error);

    player.stop();
    check(!player.isRunning());
};

auto tStartConfig = test("MSampler/Player/dropsTheCaptureSideOfAConfig") = []
{
    // A duplex config would cost a microphone permission for a Mixer that only
    // plays; the Player opens its output side alone.
    auto player = Player();
    auto config = player.getDevices().getDefaultDuplexConfig();
    auto error = player.start(config);
    checkStarted(player, error);

    if (error == Error::NoError)
        check(player.getDevices().getStreamSampleRate() > 0);

    player.stop();
    check(!player.isRunning());
};

auto tNoRestart = test("MSampler/Player/pollDoesNothingWithoutARequest") = []
{
    auto player = Player();
    check(!player.poll());

    player.start();
    check(!player.poll());
    player.stop();
    check(!player.poll());
};

auto tReprepare = test("MSampler/Player/pollRepreparesForTheRateTheStreamTurnedUpAt") = []
{
    auto player = Player();
    auto& engine = player.getEngine();

    // Bound and prepared whether or not a device opened; stopped, so this thread
    // can play the device's part.
    player.start();
    player.stop();

    auto rate = otherRateThan(engine.getSpec().sampleRate);
    auto block = FakeBlock();
    auto info = block.info(rate);
    engine.process(info);

    // Never rendered at the wrong rate, and never prepared on the audio thread:
    // silenced, with a restart asked for.
    check(block.isSilent());
    check(engine.getSpec().sampleRate != rate);

    check(player.poll());

    auto restarted = player.isRunning();
    auto streamRate = player.getDevices().getStreamSampleRate();
    player.stop();

    // Prepared for the rate the block came at, or, where a device then opened,
    // for the rate it runs. A device that opens at another rate and then fails
    // to re-open at it, or drops the stream right after (a busy PipeWire graph
    // does both), leaves the Engine stopped but prepared for the device's rate,
    // so a stopped Player only promises a spec it can render with.
    if (restarted)
        check(engine.getSpec().sampleRate == streamRate);
    else
        check(engine.getSpec().sampleRate > 0.0);

    check(!player.poll());

    // The Mixer was prepared too: with the stream stopped, render it here.
    auto& mixer = player.getMixer();
    check(mixer.play(constantSample(0.5f, 1000)));

    auto out = MS::Buffer(2, 64);
    mixer.render(out);
    check(out[0][0] == 0.5f && out[1][63] == 0.5f);
};

bool pumpUntil(const std::function<bool()>& ready)
{
    return eacp::Threads::runEventLoopUntil(ready, eacp::Time::MS {5000});
}

auto tTimer = test("MSampler/Player/itsTimerGrantsARestartOnItsOwn") = []
{
    // An app running eacp's loop never calls poll(): the Player's timer does.
    auto player = Player();
    auto& engine = player.getEngine();

    player.start();
    player.stop();

    auto before = engine.getSpec().sampleRate;
    auto rate = otherRateThan(before);
    auto block = FakeBlock();
    auto info = block.info(rate);
    engine.process(info);

    auto restarted = [&]
    { return player.isRunning() || engine.getSpec().sampleRate != before; };

    check(pumpUntil(restarted));

    player.stop();
    check(!player.poll());
};

auto tDestroyRunning = test("MSampler/Player/destroyingARunningPlayerStopsItFirst") = []
{
    auto music = constantSample(0.f, 48000);
    check(music.use_count() == 2); // ours and the reaper's

    {
        auto player = Player();
        player.start();
        check(player.getMixer().playMusic(music));
        check(player.getMixer().play(music));
    }

    // The stream stopped before the Mixer went, and the Mixer let go of it.
    check(music.use_count() == 2);

    // The device is free for the next one.
    auto again = Player();
    auto error = again.start();
    checkStarted(again, error);
};

} // namespace
} // namespace MSamplerPlayerTests
