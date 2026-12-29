#include "SampleFifo.h"

#include <algorithm>
#include <bit>

namespace MakeASound
{

static_assert(std::atomic<std::uint32_t>::is_always_lock_free);

namespace
{
constexpr auto maxSampleFifoCapacity = 1 << 30;

int getSampleFifoCapacity(int minimumCapacity) noexcept
{
    auto clamped = std::clamp(minimumCapacity, 1, maxSampleFifoCapacity);
    return static_cast<int>(std::bit_ceil(static_cast<std::uint32_t>(clamped)));
}

void mixToMono(const Buffer& source, int firstSample, Channel destination) noexcept
{
    destination.fill(0.f);

    for (auto channel: source)
        for (auto i = 0; i < destination.size(); ++i)
            destination[i] += channel[firstSample + i];

    auto gain = 1.f / static_cast<float>(source.getNumChannels());

    for (auto& sample: destination)
        sample *= gain;
}
} // namespace

SampleFifo::SampleFifo(int minimumCapacity)
{
    samples.resize(getSampleFifoCapacity(minimumCapacity));
}

int SampleFifo::push(ConstChannel source) noexcept
{
    auto region = getWritable(source.size());

    std::copy_n(source.begin(), region.first.size(), region.first.begin());
    std::copy_n(source.begin() + region.first.size(),
                region.second.size(),
                region.second.begin());

    return finishWrite(region);
}

int SampleFifo::pushMono(const Buffer& source) noexcept
{
    if (source.isEmpty())
        return 0;

    auto region = getWritable(source.getNumSamples());

    mixToMono(source, 0, region.first);
    mixToMono(source, region.first.size(), region.second);

    return finishWrite(region);
}

int SampleFifo::getNumAvailable() const noexcept
{
    return static_cast<int>(written.load(std::memory_order_acquire)
                            - read.load(std::memory_order_relaxed));
}

int SampleFifo::pop(Channel destination) noexcept
{
    auto region = getReadable(std::min(destination.size(), getNumAvailable()));

    std::copy_n(region.first.begin(), region.first.size(), destination.begin());
    std::copy_n(region.second.begin(),
                region.second.size(),
                destination.begin() + region.first.size());

    return finishRead(region);
}

void SampleFifo::discard() noexcept
{
    read.store(written.load(std::memory_order_acquire), std::memory_order_release);
}

int SampleFifo::Region::size() const noexcept
{
    return first.size() + second.size();
}

SampleFifo::Region SampleFifo::getRegion(std::uint32_t position, int size) noexcept
{
    auto capacity = getCapacity();
    auto start =
        static_cast<int>(position & static_cast<std::uint32_t>(capacity - 1));
    auto firstSize = std::min(size, capacity - start);

    return {{samples.data() + start, firstSize}, {samples.data(), size - firstSize}};
}

SampleFifo::Region SampleFifo::getWritable(int size) noexcept
{
    auto position = written.load(std::memory_order_relaxed);
    auto used = static_cast<int>(position - read.load(std::memory_order_acquire));

    return getRegion(position, std::clamp(size, 0, getCapacity() - used));
}

SampleFifo::Region SampleFifo::getReadable(int size) noexcept
{
    return getRegion(read.load(std::memory_order_relaxed), size);
}

int SampleFifo::finishWrite(const Region& region) noexcept
{
    written.fetch_add(static_cast<std::uint32_t>(region.size()),
                      std::memory_order_release);
    return region.size();
}

int SampleFifo::finishRead(const Region& region) noexcept
{
    read.fetch_add(static_cast<std::uint32_t>(region.size()),
                   std::memory_order_release);
    return region.size();
}

} // namespace MakeASound
