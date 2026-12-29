#include "SampleVoice.h"

#include <ESIMD/ESIMD.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace MakeASound::MSampler
{
namespace
{
constexpr auto maxRunSize = 256;

using RunSamples = std::array<float, maxRunSize>;

int countSamplesBefore(double limit,
                       double position,
                       double step,
                       int maxCount) noexcept
{
    constexpr auto roundingMargin = 1.0e-6;

    auto count = std::ceil((limit - roundingMargin - position) / step);
    return static_cast<int>(std::clamp(count, 1.0, static_cast<double>(maxCount)));
}

// Output samples that read the sample in one way, from start to end.
struct Run
{
    enum class Reading
    {
        WholeFrames,
        BetweenFrames,
        AfterLastFrame
    };

    // The result is valid as long as both the channel and the scratch are.
    const float* read(const float* channel, RunSamples& scratch) const noexcept
    {
        if (reading == Reading::WholeFrames)
            return channel + static_cast<int>(position);

        if (reading == Reading::BetweenFrames)
        {
            esimd::readInterpolated(channel, position, step, scratch.data(), count);
            return scratch.data();
        }

        const float lastPair[] = {channel[lastFrame], channel[frameAfterLast]};
        auto positionInPair = position - static_cast<double>(lastFrame);
        esimd::readInterpolated(
            lastPair, positionInPair, step, scratch.data(), count);
        return scratch.data();
    }

    Reading reading;
    double position;
    double step;
    int lastFrame;
    int frameAfterLast;
    int count;
};

Run findRun(
    double position, double step, int frames, bool looping, int maxCount) noexcept
{
    auto lastFrame = frames - 1;
    auto frameAfterLast = looping ? 0 : lastFrame;

    auto makeRun = [&](Run::Reading reading, int endFrame) noexcept
    {
        auto count = countSamplesBefore(
            static_cast<double>(endFrame), position, step, maxCount);

        return Run {reading, position, step, lastFrame, frameAfterLast, count};
    };

    if (step == 1.0 && position == std::floor(position))
        return makeRun(Run::Reading::WholeFrames, frames);

    if (position < static_cast<double>(lastFrame))
        return makeRun(Run::Reading::BetweenFrames, lastFrame);

    return makeRun(Run::Reading::AfterLastFrame, frames);
}

struct Level
{
    void addTo(float* out, const float* in, int count) const noexcept
    {
        if (ramp != nullptr)
            esimd::multiplyAdd(in, ramp, out, out, count);
        else
            esimd::multiplyAdd(in, steady, out, out, count);
    }

    float steady = 1.f;
    const float* ramp = nullptr;
};

void addAverage(const Buffer& audio,
                const Run& run,
                const Level& level,
                float* out) noexcept
{
    auto channels = audio.getNumChannels();
    RunSamples sum;
    RunSamples scratch;
    const auto* sumSoFar = run.read(audio.getChannelPointer(0), sum);

    for (auto channel = 1; channel < channels; ++channel)
    {
        const auto* samples = run.read(audio.getChannelPointer(channel), scratch);
        esimd::add(sumSoFar, samples, sum.data(), run.count);
        sumSoFar = sum.data();
    }

    auto averageGain = 1.f / static_cast<float>(channels);
    esimd::multiplyByScalar(sumSoFar, averageGain, sum.data(), run.count);
    level.addTo(out, sum.data(), run.count);
}

void addRun(const Buffer& audio,
            const Run& run,
            const Level& level,
            Buffer& output,
            int start) noexcept
{
    auto sampleChannels = audio.getNumChannels();
    auto outputChannels = output.getNumChannels();

    if (sampleChannels > 1 && outputChannels == 1)
    {
        addAverage(audio, run, level, output.getChannelPointer(0) + start);
        return;
    }

    RunSamples scratch;

    if (sampleChannels == 1 && outputChannels > 1)
    {
        const auto* samples = run.read(audio.getChannelPointer(0), scratch);
        level.addTo(output.getChannelPointer(0) + start, samples, run.count);
        level.addTo(output.getChannelPointer(1) + start, samples, run.count);
        return;
    }

    auto mappedChannels = std::min(sampleChannels, outputChannels);

    for (auto channel = 0; channel < mappedChannels; ++channel)
    {
        const auto* samples = run.read(audio.getChannelPointer(channel), scratch);
        level.addTo(output.getChannelPointer(channel) + start, samples, run.count);
    }
}
} // namespace

void SampleVoice::start(SamplePtr sampleToPlay,
                        double deviceRate,
                        bool shouldLoop,
                        float gainToUse) noexcept
{
    clear();

    if (sampleToPlay == nullptr || sampleToPlay->isEmpty())
        return;

    sample = std::move(sampleToPlay);
    looping = shouldLoop;
    gain = std::max(0.f, gainToUse);
    setDeviceRate(deviceRate);
}

void SampleVoice::setDeviceRate(double deviceRate) noexcept
{
    if (sample == nullptr || deviceRate <= 0.0)
    {
        step = 1.0;
        return;
    }

    step = sample->getSampleRate() / deviceRate;
}

void SampleVoice::clear() noexcept
{
    sample.reset();
    position = 0.0;
    step = 1.0;
    gain = 1.f;
    looping = false;
    paused = false;
    fade = 1.f;
    fadeTarget = 1.f;
    fadeIncrement = 0.f;
    fadeAction = FadeAction::None;
}

void SampleVoice::stop(int fadeSamples) noexcept
{
    if (sample == nullptr)
        return;

    if (paused)
    {
        clear();
        return;
    }

    fadeTo(0.f, fadeSamples, FadeAction::Stop);
}

void SampleVoice::pause(int fadeSamples) noexcept
{
    if (sample == nullptr || paused || isStopping())
        return;

    fadeTo(0.f, fadeSamples, FadeAction::Pause);
}

void SampleVoice::resume(int fadeSamples) noexcept
{
    if (sample == nullptr || isStopping())
        return;

    paused = false;
    fadeTo(1.f, fadeSamples, FadeAction::None);
}

void SampleVoice::fadeTo(float target, int fadeSamples, FadeAction action) noexcept
{
    fadeTarget = target;
    fadeAction = action;

    if (fadeSamples > 0 && fade != target)
    {
        fadeIncrement = (target - fade) / static_cast<float>(fadeSamples);
        return;
    }

    finishFade();
}

void SampleVoice::finishFade() noexcept
{
    fade = fadeTarget;
    fadeIncrement = 0.f;

    if (fadeAction == FadeAction::Stop)
        clear();
    else if (fadeAction == FadeAction::Pause)
    {
        paused = true;
        fadeAction = FadeAction::None;
    }
}

int SampleVoice::advanceFade(float* levels, int maxCount) noexcept
{
    auto current = fade;
    auto count = 0;
    auto arrived = false;

    while (count < maxCount && !arrived)
    {
        levels[count] = gain * current;
        ++count;

        current += fadeIncrement;
        arrived =
            fadeIncrement > 0.f ? current >= fadeTarget : current <= fadeTarget;
    }

    fade = arrived ? fadeTarget : current;
    return count;
}

bool SampleVoice::addTo(Buffer& output) noexcept
{
    if (sample == nullptr)
        return false;

    if (paused)
        return true;

    const auto& audio = sample->getAudio();
    auto frames = audio.getNumSamples();
    auto numSamples = output.getNumSamples();
    auto start = 0;
    RunSamples ramp;

    while (start < numSamples)
    {
        if (position >= static_cast<double>(frames))
        {
            if (!looping)
            {
                clear();
                return false;
            }

            position = std::fmod(position, static_cast<double>(frames));
        }

        auto maxCount = std::min(numSamples - start, maxRunSize);
        auto run = findRun(position, step, frames, looping, maxCount);
        auto level = Level {gain * fade};
        auto wasFading = isFading();

        if (wasFading)
        {
            run.count = advanceFade(ramp.data(), run.count);
            level.ramp = ramp.data();
        }

        addRun(audio, run, level, output, start);

        position += static_cast<double>(run.count) * step;
        start += run.count;

        if (wasFading && !isFading())
            finishFade();

        if (sample == nullptr)
            return false;

        if (paused)
            return true;
    }

    return true;
}

} // namespace MakeASound::MSampler
