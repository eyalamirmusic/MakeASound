// Tests for MSampler's SampleVoice, compared sample by sample with a voice that
// works out every output sample on its own.

#include <MakeASound/MSampler/MSampler.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace MSamplerVoiceTests
{
using namespace nano;

using MakeASound::Buffer;
using MakeASound::MSampler::SamplePtr;
using MakeASound::MSampler::SampleVoice;

namespace
{
constexpr auto deviceRate = 48000.0;
constexpr auto voiceGain = 0.7f;
constexpr auto background = 0.25f;

class PerSampleVoice
{
public:
    PerSampleVoice(SamplePtr sampleToPlay, bool shouldLoop)
        : sample(std::move(sampleToPlay))
        , step(sample->getSampleRate() / deviceRate)
        , looping(shouldLoop)
    {
    }

    void setDeviceRate(double rate) { step = sample->getSampleRate() / rate; }

    void stop(int fadeSamples)
    {
        if (active && paused)
            active = false;
        else
            fadeTo(0.f, fadeSamples, true);
    }

    void pause(int fadeSamples) { fadeTo(0.f, fadeSamples, false); }

    void resume(int fadeSamples)
    {
        paused = false;
        fadeTo(1.f, fadeSamples, false);
    }

    bool addTo(Buffer& output)
    {
        for (auto i = 0; i < output.getNumSamples() && active && !paused; ++i)
        {
            if (!wrapPosition())
                break;

            addSample(output, i);
            position += step;
            advanceFade();
        }

        return active;
    }

    bool isActive() const { return active; }
    bool isPaused() const { return active && paused; }
    double getPosition() const { return active ? position : 0.0; }

private:
    void fadeTo(float target, int fadeSamples, bool stopsAtTarget)
    {
        fadeTarget = target;
        fadeIncrement = (target - fade) / static_cast<float>(fadeSamples);
        stopping = stopsAtTarget;
    }

    void advanceFade()
    {
        if (fade == fadeTarget)
            return;

        fade += fadeIncrement;

        if (fadeIncrement > 0.f ? fade < fadeTarget : fade > fadeTarget)
            return;

        fade = fadeTarget;

        if (stopping)
            active = false;
        else
            paused = fadeTarget == 0.f;
    }

    bool wrapPosition()
    {
        auto frames = static_cast<double>(sample->getNumFrames());

        if (position < frames)
            return true;

        active = looping;
        position = std::fmod(position, frames);
        return active;
    }

    float read(int channel) const
    {
        auto data = sample->getChannel(channel);
        auto index = static_cast<int>(position);
        auto fraction = static_cast<float>(position - index);
        auto afterLast = looping ? 0 : index;
        auto next = index + 1 < data.size() ? index + 1 : afterLast;
        return data[index] + (data[next] - data[index]) * fraction;
    }

    void addSample(Buffer& output, int i) const
    {
        auto level = voiceGain * fade;
        auto sampleChannels = sample->getNumChannels();
        auto outputChannels = output.getNumChannels();

        if (outputChannels == 1)
        {
            for (auto channel = 0; channel < sampleChannels; ++channel)
                output[0][i] +=
                    read(channel) * level / static_cast<float>(sampleChannels);
        }
        else if (sampleChannels == 1)
        {
            for (auto channel = 0; channel < std::min(2, outputChannels); ++channel)
                output[channel][i] += read(0) * level;
        }
        else
        {
            for (auto channel = 0;
                 channel < std::min(sampleChannels, outputChannels);
                 ++channel)
                output[channel][i] += read(channel) * level;
        }
    }

    SamplePtr sample;
    double position = 0.0;
    double step;
    bool looping;
    bool active = true;
    bool paused = false;
    bool stopping = false;
    float fade = 1.f;
    float fadeTarget = 1.f;
    float fadeIncrement = 0.f;
};

enum class Scenario
{
    Steady,
    Stop,
    StopWhilePaused,
    PauseAndResume,
    ResumeDuringFade,
    ChangeRate
};

struct Layout
{
    int sampleChannels;
    int outputChannels;
};

struct Case
{
    double step;
    int frames;
    bool looping;
    Layout layout;
    int blockSize;
    Scenario scenario;
};

SamplePtr makeTestSample(const Case& testCase)
{
    auto audio = Buffer {testCase.layout.sampleChannels, testCase.frames};

    for (auto channel = 0; channel < audio.getNumChannels(); ++channel)
        for (auto frame = 0; frame < testCase.frames; ++frame)
            audio[channel][frame] =
                std::sin(0.9f * static_cast<float>(frame)
                         + 1.3f * static_cast<float>(channel) + 0.4f);

    return MakeASound::MSampler::makeSample(std::move(audio),
                                            deviceRate * testCase.step);
}

template <typename Voice>
void applyScenario(Voice& voice, const Case& testCase, int blockIndex)
{
    constexpr auto fadeSamples = 45;
    auto firstBlock = 40 / testCase.blockSize + 1;
    auto blocksPerFade = fadeSamples / testCase.blockSize + 1;
    auto afterFade = firstBlock + blocksPerFade + 1;

    switch (testCase.scenario)
    {
        case Scenario::Steady:
            break;

        case Scenario::Stop:
            if (blockIndex == firstBlock)
                voice.stop(fadeSamples);
            break;

        case Scenario::StopWhilePaused:
            if (blockIndex == firstBlock)
                voice.pause(fadeSamples);
            else if (blockIndex == afterFade)
                voice.stop(fadeSamples);
            break;

        case Scenario::PauseAndResume:
            if (blockIndex == firstBlock)
                voice.pause(fadeSamples);
            else if (blockIndex == afterFade)
                voice.resume(fadeSamples);
            break;

        case Scenario::ResumeDuringFade:
            if (blockIndex == firstBlock)
                voice.pause(10 * fadeSamples);
            else if (blockIndex == firstBlock + 1)
                voice.resume(fadeSamples);
            break;

        case Scenario::ChangeRate:
            if (blockIndex == firstBlock)
                voice.setDeviceRate(deviceRate * testCase.step);
            break;
    }
}

bool isSameOutput(const Buffer& a, const Buffer& b)
{
    for (auto channel = 0; channel < a.getNumChannels(); ++channel)
        for (auto i = 0; i < a.getNumSamples(); ++i)
            if (!(std::abs(a[channel][i] - b[channel][i]) <= 1.0e-5f))
                return false;

    return true;
}

// The end of a loop and its start are the same place.
bool isSamePosition(double a, double b, const Case& testCase)
{
    constexpr auto tolerance = 1.0e-6;
    auto distance = std::abs(a - b);

    return distance <= tolerance
           || (testCase.looping
               && std::abs(distance - testCase.frames) <= tolerance);
}

bool matchesPerSampleVoice(const Case& testCase)
{
    auto sample = makeTestSample(testCase);
    auto voice = SampleVoice {};
    voice.start(sample, deviceRate, testCase.looping, voiceGain);
    auto reference = PerSampleVoice {sample, testCase.looping};

    auto numBlocks = std::max(4, 400 / testCase.blockSize);
    auto actual = Buffer {testCase.layout.outputChannels, testCase.blockSize};
    auto expected = Buffer {testCase.layout.outputChannels, testCase.blockSize};

    for (auto block = 0; block < numBlocks; ++block)
    {
        if (reference.isActive())
        {
            applyScenario(voice, testCase, block);
            applyScenario(reference, testCase, block);
        }

        actual.fill(background);
        expected.fill(background);

        if (voice.addTo(actual) != reference.addTo(expected)
            || voice.isActive() != reference.isActive()
            || voice.isPaused() != reference.isPaused()
            || !isSamePosition(
                voice.getPosition(), reference.getPosition(), testCase)
            || !isSameOutput(actual, expected))
            return false;
    }

    return true;
}

bool everyCaseMatches(const std::vector<Layout>& layouts,
                      const std::vector<Scenario>& scenarios)
{
    for (auto layout: layouts)
        for (auto scenario: scenarios)
            for (auto step: {0.3, 0.5, 0.91875, 1.0, 1.0594631, 2.0, 3.7, 130.3})
                for (auto frames: {1, 2, 5, 100, 1000})
                    for (auto looping: {false, true})
                        for (auto blockSize: {1, 7, 64, 333})
                            if (!matchesPerSampleVoice({step,
                                                        frames,
                                                        looping,
                                                        layout,
                                                        blockSize,
                                                        scenario}))
                                return false;

    return true;
}

auto tLayouts = test("MSampler/SampleVoice/everyLayoutMatchesPerSample") = []
{
    auto layouts = std::vector<Layout> {
        {1, 0}, {1, 1}, {1, 2}, {1, 4}, {2, 1}, {2, 2}, {2, 4}, {3, 1}, {3, 2}};

    check(everyCaseMatches(layouts, {Scenario::Steady, Scenario::Stop}));
};

auto tStop = test("MSampler/SampleVoice/stopMidBlockMatchesPerSample") = []
{ check(everyCaseMatches({{2, 2}}, {Scenario::Stop, Scenario::StopWhilePaused})); };

auto tPause = test("MSampler/SampleVoice/pauseMidBlockMatchesPerSample") = []
{
    check(everyCaseMatches({{1, 2}, {2, 1}},
                           {Scenario::PauseAndResume, Scenario::ResumeDuringFade}));
};

auto tChangeRate = test("MSampler/SampleVoice/changedRateMatchesPerSample") = []
{ check(everyCaseMatches({{2, 2}}, {Scenario::ChangeRate})); };

auto tPausePosition = test("MSampler/SampleVoice/pauseKeepsTheFadesPosition") = []
{
    constexpr auto fadeSamples = 4;
    auto audio = Buffer {1, 100};
    audio.fill(1.f);

    auto voice = SampleVoice {};
    voice.start(MakeASound::MSampler::makeSample(std::move(audio), deviceRate),
                deviceRate,
                false,
                1.f);
    voice.pause(fadeSamples);

    auto output = Buffer {1, 16};
    check(voice.addTo(output));
    check(voice.isPaused());
    check(voice.getPosition() == static_cast<double>(fadeSamples));
    check(output[0][fadeSamples - 1] == 0.25f);
    check(output[0][fadeSamples] == 0.f);
};

} // namespace
} // namespace MSamplerVoiceTests
