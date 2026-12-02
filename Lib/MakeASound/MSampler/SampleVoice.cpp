#include "SampleVoice.h"

#include <algorithm>
#include <cmath>

namespace MakeASound::MSampler
{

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

    // Already silent: nothing to fade.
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

    fade = target;
    fadeIncrement = 0.f;

    if (action == FadeAction::Stop)
        clear();
    else if (action == FadeAction::Pause)
    {
        paused = true;
        fadeAction = FadeAction::None;
    }
}

bool SampleVoice::advanceFade() noexcept
{
    if (fade == fadeTarget)
        return true;

    fade += fadeIncrement;

    auto arrived = fadeIncrement > 0.f ? fade >= fadeTarget : fade <= fadeTarget;

    if (!arrived)
        return true;

    fade = fadeTarget;
    fadeIncrement = 0.f;

    if (fadeAction == FadeAction::Stop)
    {
        clear();
        return false;
    }

    if (fadeAction == FadeAction::Pause)
    {
        paused = true;
        fadeAction = FadeAction::None;
    }

    return true;
}

bool SampleVoice::addTo(Buffer& output) noexcept
{
    if (sample == nullptr)
        return false;

    if (paused)
        return true;

    const auto& audio = sample->getAudio();
    auto frames = audio.getNumSamples();
    auto sampleChannels = audio.getNumChannels();
    auto outputChannels = output.getNumChannels();
    auto numSamples = output.getNumSamples();
    auto mappedChannels = std::min(sampleChannels, outputChannels);
    auto averageGain = 1.f / static_cast<float>(sampleChannels);

    for (auto i = 0; i < numSamples; ++i)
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

        auto index = static_cast<int>(position);
        auto fraction = static_cast<float>(position - static_cast<double>(index));
        auto nextIndex = index + 1;

        // A loop reads across its seam into frame 0; a one-shot holds its last
        // frame rather than ramping towards a silence that is not in the file.
        if (nextIndex >= frames)
            nextIndex = looping ? 0 : index;

        auto read = [&](int channel) noexcept
        {
            const auto* data = audio.getChannelPointer(channel);
            auto current = data[index];
            return current + (data[nextIndex] - current) * fraction;
        };

        auto level = gain * fade;

        if (outputChannels == 1)
        {
            auto sum = 0.f;

            for (auto channel = 0; channel < sampleChannels; ++channel)
                sum += read(channel);

            output.getChannelPointer(0)[i] += sum * averageGain * level;
        }
        else if (sampleChannels == 1 && outputChannels > 1)
        {
            auto value = read(0) * level;
            output.getChannelPointer(0)[i] += value;
            output.getChannelPointer(1)[i] += value;
        }
        else
        {
            for (auto channel = 0; channel < mappedChannels; ++channel)
                output.getChannelPointer(channel)[i] += read(channel) * level;
        }

        position += step;

        if (!advanceFade())
            return false;

        if (paused)
            return true;
    }

    return true;
}

} // namespace MakeASound::MSampler
