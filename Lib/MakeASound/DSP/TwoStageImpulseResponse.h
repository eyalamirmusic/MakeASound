#pragma once

#include "PartitionedImpulseResponse.h"

#include <memory>

namespace MakeASound::DSP
{

// An impulse response prepared for TwoStageConvolver. One instance can serve several
// threads at once.
class TwoStageImpulseResponse
{
public:
    using StagePtr = std::shared_ptr<const PartitionedImpulseResponse>;

    // Allocates. Chooses the tail's block size.
    TwoStageImpulseResponse(ConstChannel impulseResponse, int maxBlockSize);

    // Allocates. The tail's blocks hold maxTailBlockSize samples, but no fewer than
    // the head's, and both sizes are rounded up to a power of two. Without samples or
    // a positive maxBlockSize, every convolution is silent.
    TwoStageImpulseResponse(ConstChannel impulseResponse,
                            int maxBlockSize,
                            int maxTailBlockSize);

    bool isEmpty() const noexcept { return head == nullptr || head->isEmpty(); }

    // As much of the response's start as one block of the tail holds.
    const StagePtr& getHead() const noexcept { return head; }

    // The rest, or null when the head holds the whole response.
    const StagePtr& getTail() const noexcept { return tail; }

private:
    StagePtr head;
    StagePtr tail;
};

} // namespace MakeASound::DSP
