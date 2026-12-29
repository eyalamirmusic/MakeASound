#pragma once

#include "TwoStageConvolver.h"

namespace MakeASound::DSP
{

// Convolves mono or stereo audio with a mono or stereo impulse response, without
// latency. One instance serves one thread at a time.
class MultiChannelConvolver
{
public:
    // Allocates. The response is at the playback rate, and only its first two
    // channels are used. Without samples in it, every result is silent.
    MultiChannelConvolver(const Buffer& impulseResponse,
                          int numInputsToUse,
                          int numOutputsToUse,
                          int maxBlockSize);

    int getNumInputs() const noexcept { return numInputs; }
    int getNumOutputs() const noexcept { return numOutputs; }

    // The impulse response's length, or 0 when every result is silent.
    int getLengthInSamples() const noexcept { return length; }
    bool isEmpty() const noexcept { return length == 0; }

    // Allocation-free, for calls of any length. Writes the wet signal alone, and
    // clears outputs past the second. Silent on a size mismatch, or with fewer
    // channels than constructed for. An output may be the input of the same index.
    void process(const Buffer& input, Buffer& output) noexcept;

    // Allocation-free.
    void reset() noexcept;

private:
    bool canProcess(const Buffer& input, const Buffer& output) const noexcept;
    void processToMono(const Buffer& input, Channel output) noexcept;
    void processToStereo(const Buffer& input, Buffer& output) noexcept;

    int numInputs;
    int numOutputs;
    int length;

    // One for each distinct output, or none when every result is silent.
    Vector<TwoStageConvolver> convolvers;
};

} // namespace MakeASound::DSP
