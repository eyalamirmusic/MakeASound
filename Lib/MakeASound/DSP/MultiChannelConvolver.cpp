#include "MultiChannelConvolver.h"

#include <algorithm>
#include <memory>

namespace MakeASound::DSP
{
namespace
{
constexpr auto mostRoutedChannels = 2;

int countRoutedChannels(int numChannels) noexcept
{
    return std::min(numChannels, mostRoutedChannels);
}

void averageChannels(const Buffer& stereo, Channel output) noexcept
{
    auto left = stereo[0];
    auto right = stereo[1];

    for (auto index = 0; index < output.size(); ++index)
        output[index] = 0.5f * (left[index] + right[index]);
}

TwoStageConvolver::ResponsePtr prepareResponse(ConstChannel samples,
                                               int maxBlockSize)
{
    return std::make_shared<const TwoStageImpulseResponse>(samples, maxBlockSize);
}

TwoStageConvolver::ResponsePtr prepareMonoResponse(const Buffer& impulseResponse,
                                                   int maxBlockSize)
{
    if (impulseResponse.getNumChannels() == 1)
        return prepareResponse(impulseResponse[0], maxBlockSize);

    auto average = Buffer {1, impulseResponse.getNumSamples()};
    averageChannels(impulseResponse, average[0]);
    return prepareResponse(average[0], maxBlockSize);
}
} // namespace

MultiChannelConvolver::MultiChannelConvolver(const Buffer& impulseResponse,
                                             int numInputsToUse,
                                             int numOutputsToUse,
                                             int maxBlockSize)
    : numInputs(std::max(0, numInputsToUse))
    , numOutputs(std::max(0, numOutputsToUse))
    , length(impulseResponse.isEmpty() || maxBlockSize <= 0
                 ? 0
                 : impulseResponse.getNumSamples())
{
    if (isEmpty() || numInputs == 0 || numOutputs == 0)
        return;

    if (numOutputs == 1)
    {
        convolvers.create(prepareMonoResponse(impulseResponse, maxBlockSize));
        return;
    }

    auto left = prepareResponse(impulseResponse[0], maxBlockSize);
    convolvers.create(left);

    if (impulseResponse.getNumChannels() > 1)
        convolvers.create(prepareResponse(impulseResponse[1], maxBlockSize));
    else if (numInputs > 1)
        convolvers.create(left);
}

void MultiChannelConvolver::process(const Buffer& input, Buffer& output) noexcept
{
    if (!canProcess(input, output))
    {
        output.clear();
        return;
    }

    if (numOutputs == 1)
        processToMono(input, output[0]);
    else
        processToStereo(input, output);

    auto firstUnused = countRoutedChannels(numOutputs);
    output.getChannelSubset(firstUnused, output.getNumChannels()).clear();
}

void MultiChannelConvolver::reset() noexcept
{
    for (auto& convolver: convolvers)
        convolver.reset();
}

bool MultiChannelConvolver::canProcess(const Buffer& input,
                                       const Buffer& output) const noexcept
{
    return !convolvers.empty() && input.getNumSamples() == output.getNumSamples()
           && input.getNumChannels() >= countRoutedChannels(numInputs)
           && output.getNumChannels() >= countRoutedChannels(numOutputs);
}

void MultiChannelConvolver::processToMono(const Buffer& input,
                                          Channel output) noexcept
{
    if (numInputs == 1)
    {
        convolvers[0].process(input[0], output);
        return;
    }

    averageChannels(input, output);
    convolvers[0].process(output, output);
}

void MultiChannelConvolver::processToStereo(const Buffer& input,
                                            Buffer& output) noexcept
{
    if (convolvers.size() == 1)
    {
        convolvers[0].process(input[0], output[0]);
        std::copy(output[0].begin(), output[0].end(), output[1].begin());
        return;
    }

    auto rightInput = countRoutedChannels(numInputs) - 1;
    convolvers[1].process(input[rightInput], output[1]);
    convolvers[0].process(input[0], output[0]);
}

} // namespace MakeASound::DSP
