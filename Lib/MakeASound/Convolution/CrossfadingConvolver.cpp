#include "CrossfadingConvolver.h"

#include <algorithm>
#include <utility>

namespace MakeASound::Convolution
{
namespace
{
constexpr auto mostWetChannels = 2;

void render(const ConvolverPtr& convolver,
            const Buffer& input,
            Buffer& output) noexcept
{
    if (convolver != nullptr)
        convolver->process(input, output);
    else
        output.clear();
}

void resetConvolver(const ConvolverPtr& convolver) noexcept
{
    if (convolver != nullptr)
        convolver->reset();
}
} // namespace

void CrossfadingConvolver::prepare(const ConvolverPtr& initial,
                                   int numOutputs,
                                   int maxBlockSize,
                                   int fadeLengthToUse)
{
    outgoingScratch.setSize(std::clamp(numOutputs, 0, mostWetChannels),
                            std::max(0, maxBlockSize));
    fadeLength = std::max(1, fadeLengthToUse);
    current = initial;
    next = nullptr;
    fading = false;
    resetConvolver(current);
}

void CrossfadingConvolver::fadeTo(const ConvolverPtr& convolver) noexcept
{
    if (convolver == current)
        return;

    next = convolver;
    fadePosition = 0;
    fading = true;
}

void CrossfadingConvolver::process(const Buffer& input, Buffer& output) noexcept
{
    if (!fading)
    {
        render(current, input, output);
        return;
    }

    auto outgoing = outgoingScratch.getSubBuffer(0, output.getNumSamples())
                        .getChannelSubset(0, output.getNumChannels());
    render(current, input, outgoing);
    render(next, input, output);
    mixFade(outgoing, output);

    fadePosition += output.getNumSamples();

    if (fadePosition >= fadeLength)
        endFade();
}

void CrossfadingConvolver::reset() noexcept
{
    if (fading)
        endFade();

    resetConvolver(current);
}

void CrossfadingConvolver::mixFade(const Buffer& outgoing, Buffer& output) noexcept
{
    auto numChannels = std::min(outgoing.getNumChannels(), output.getNumChannels());
    auto fadeSamples = std::min(outgoing.getNumSamples(), fadeLength - fadePosition);
    auto step = 1.f / static_cast<float>(fadeLength);

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto from = outgoing[channel];
        auto to = output[channel];

        for (auto index = 0; index < fadeSamples; ++index)
        {
            auto gain = static_cast<float>(fadePosition + index + 1) * step;
            to[index] = gain * to[index] + (1.f - gain) * from[index];
        }
    }
}

void CrossfadingConvolver::endFade() noexcept
{
    current = std::move(next);
    next = nullptr;
    fading = false;
}

} // namespace MakeASound::Convolution
