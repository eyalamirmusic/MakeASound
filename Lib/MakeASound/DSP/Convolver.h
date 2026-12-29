#pragma once

#include "FFT.h"
#include "PartitionedImpulseResponse.h"

#include <memory>

namespace MakeASound::DSP
{

enum class ConvolverLatency
{
    // Transforms on every call, so it costs more when calls are short.
    Zero,
    OneBlock
};

// Convolves one channel. One instance serves one thread at a time.
class Convolver
{
public:
    using ResponsePtr = std::shared_ptr<const PartitionedImpulseResponse>;

    // Allocates. With a null or empty response, every result is silent.
    explicit Convolver(ResponsePtr responseToUse,
                       ConvolverLatency latencyModeToUse = ConvolverLatency::Zero);

    // In samples: 0, or the response's block size.
    int getLatency() const noexcept;

    // Allocation-free, for calls of any length. Silent on a size mismatch. The two
    // may be the same samples, but not overlap in part.
    void process(ConstChannel input, Channel output) noexcept;

    // Allocation-free.
    void reset() noexcept;

private:
    bool hasResponse() const noexcept { return !history.isEmpty(); }
    int getCurrentBlockStart() const noexcept { return fft.getSize() - blockSize; }

    void processWithinBlock(ConstChannel input, Channel output) noexcept;
    void processWithoutLatency(Channel output) noexcept;
    void processWithLatency(Channel output) noexcept;

    void addToWindow(ConstChannel input) noexcept;
    void copyResultTo(Channel output) const noexcept;
    void startNextBlock() noexcept;
    void sumPartitionsFrom(int firstPartition) noexcept;
    void addProduct(const ConstSpectrumView& a,
                    const ConstSpectrumView& b,
                    const SpectrumView& sum) const noexcept;
    int getHistorySlot(int partitionsAgo) const noexcept;

    ResponsePtr response;
    ConvolverLatency latencyMode;
    int blockSize = 0;
    int numPartitions = 0;
    int numFilled = 0;

    // The current block's place in its partition, which picks a ring of history.
    int blockInPartition = 0;
    int newestInRing = 0;

    FFT fft;
    Detail::SpectrumKernel spectrumKernel;

    // The windows' spectra, in one ring for each block of a partition. A ring's
    // windows lie a partition apart, from the newest on in order of age.
    SpectrumBank history;
    SpectrumBank sums;

    // The latest input, ending with the current block.
    Buffer window;
    Buffer result;
};

} // namespace MakeASound::DSP
