#pragma once

#include "ConvolverPublisher.h"

namespace MakeASound::Convolution
{

// Moves from one convolver to the next with a linear crossfade, both running
// meanwhile. One thread at a time.
class CrossfadingConvolver
{
public:
    // Allocates. Starts with the convolver at full level.
    void prepare(const ConvolverPtr& initial,
                 int numOutputs,
                 int maxBlockSize,
                 int fadeLengthToUse);

    bool isFading() const noexcept { return fading; }

    // Not while isFading().
    void fadeTo(const ConvolverPtr& convolver) noexcept;

    // Up to the prepared block size. An output may be the input of the same index.
    // Silent with fewer channels than prepared for.
    void process(const Buffer& input, Buffer& output) noexcept;

    // Ends a fade at once.
    void reset() noexcept;

private:
    void mixFade(const Buffer& outgoing, Buffer& output) noexcept;
    void endFade() noexcept;

    ConvolverPtr current;
    ConvolverPtr next;
    Buffer outgoingScratch;
    int fadeLength = 1;
    int fadePosition = 0;
    bool fading = false;
};

} // namespace MakeASound::Convolution
