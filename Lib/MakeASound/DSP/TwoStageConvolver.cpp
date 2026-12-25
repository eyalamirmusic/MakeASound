#include "TwoStageConvolver.h"

#include <algorithm>

namespace MakeASound::DSP
{
namespace
{
Convolver::ResponsePtr getHeadOf(const TwoStageImpulseResponse* response) noexcept
{
    return response == nullptr ? nullptr : response->getHead();
}

Convolver::ResponsePtr getTailOf(const TwoStageImpulseResponse* response) noexcept
{
    return response == nullptr ? nullptr : response->getTail();
}
} // namespace

TwoStageConvolver::TwoStageConvolver(const ResponsePtr& response)
    : head(getHeadOf(response.get()), ConvolverLatency::Zero)
    , tail(getTailOf(response.get()), ConvolverLatency::OneBlock)
{
    if (tail.getLatency() > 0)
        tailOutput.setSize(1, tail.getLatency());
}

void TwoStageConvolver::process(ConstChannel input, Channel output) noexcept
{
    if (!hasTail() || input.size() != output.size())
    {
        head.process(input, output);
        return;
    }

    for (auto start = 0; start < input.size();)
    {
        auto length = std::min(tailOutput.getNumSamples(), input.size() - start);

        processBothStages(input.subspan(start, length),
                          output.subspan(start, length));
        start += length;
    }
}

void TwoStageConvolver::reset() noexcept
{
    head.reset();
    tail.reset();
}

void TwoStageConvolver::processBothStages(ConstChannel input,
                                          Channel output) noexcept
{
    auto late = tailOutput[0].first(input.size());

    tail.process(input, late);
    head.process(input, output);

    for (auto index = 0; index < output.size(); ++index)
        output[index] += late[index];
}

} // namespace MakeASound::DSP
