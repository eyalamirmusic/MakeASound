#pragma once

#include "Convolver.h"
#include "TwoStageImpulseResponse.h"

#include <memory>

namespace MakeASound::DSP
{

// Convolves one channel without latency, at a lower cost than Convolver when the
// response is long. One instance serves one thread at a time.
class TwoStageConvolver
{
public:
    using ResponsePtr = std::shared_ptr<const TwoStageImpulseResponse>;

    // Allocates. With a null or empty response, every result is silent.
    explicit TwoStageConvolver(const ResponsePtr& response);

    // In samples: always 0.
    int getLatency() const noexcept { return head.getLatency(); }

    // Allocation-free, for calls of any length. Silent on a size mismatch. The two
    // may be the same samples, but not overlap in part.
    void process(ConstChannel input, Channel output) noexcept;

    // Allocation-free.
    void reset() noexcept;

private:
    bool hasTail() const noexcept { return !tailOutput.isEmpty(); }
    void processBothStages(ConstChannel input, Channel output) noexcept;

    Convolver head;

    // Its latency is where its part of the response starts.
    Convolver tail;
    Buffer tailOutput;
};

} // namespace MakeASound::DSP
