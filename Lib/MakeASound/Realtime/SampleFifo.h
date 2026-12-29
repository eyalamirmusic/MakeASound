#pragma once

#include "../Audio/Buffer.h"
#include "../Audio/Channel.h"

#include <atomic>
#include <cstdint>

namespace MakeASound
{

// Mono samples from one producer thread to one consumer thread. Allocates only when
// constructed.
class SampleFifo
{
public:
    // Rounded up to a power of two.
    explicit SampleFifo(int minimumCapacity);

    SampleFifo(const SampleFifo&) = delete;
    SampleFifo& operator=(const SampleFifo&) = delete;

    int getCapacity() const noexcept { return samples.size(); }

    // Producer thread only. Returns how many samples fitted; the rest are dropped.
    int push(ConstChannel source) noexcept;

    // Producer thread only. Pushes the average of the channels.
    int pushMono(const Buffer& source) noexcept;

    // Consumer thread only. A lower bound: the producer may add more meanwhile.
    int getNumAvailable() const noexcept;

    // Consumer thread only. Returns how many samples it wrote.
    int pop(Channel destination) noexcept;

    // Consumer thread only. Passes everything available to consume(ConstChannel), in
    // order and in at most two parts, valid during the call. Returns the total.
    template <typename Consume>
    int popAll(Consume&& consume)
    {
        auto region = getReadable(getNumAvailable());

        if (!region.first.empty())
            consume(ConstChannel {region.first});

        if (!region.second.empty())
            consume(ConstChannel {region.second});

        return finishRead(region);
    }

    // Consumer thread only.
    void discard() noexcept;

private:
    struct Region
    {
        int size() const noexcept;

        Channel first;
        Channel second;
    };

    Region getRegion(std::uint32_t position, int size) noexcept;
    Region getWritable(int size) noexcept;
    Region getReadable(int size) noexcept;
    int finishWrite(const Region& region) noexcept;
    int finishRead(const Region& region) noexcept;

    Vector<float> samples;
    std::atomic<std::uint32_t> written {0};
    std::atomic<std::uint32_t> read {0};
};

} // namespace MakeASound
