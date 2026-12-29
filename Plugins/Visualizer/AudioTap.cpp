#include "AudioTap.h"

namespace Visualizer
{
namespace
{
constexpr auto tapCapacity = 1 << 16;
constexpr auto defaultSampleRate = 48000.0;
} // namespace

AudioTap::AudioTap()
    : fifo(tapCapacity)
    , sampleRate(defaultSampleRate)
{
    recent.resize(tapCapacity);
}

void AudioTap::setSampleRate(double newRate) noexcept
{
    sampleRate.store(newRate > 0.0 ? newRate : defaultSampleRate,
                     std::memory_order_relaxed);
}

double AudioTap::getSampleRate() const noexcept
{
    return sampleRate.load(std::memory_order_relaxed);
}

void AudioTap::push(const MakeASound::Buffer& audio) noexcept
{
    fifo.pushMono(audio);
}

std::int64_t AudioTap::getPosition() noexcept
{
    fifo.popAll([this](MakeASound::ConstChannel samples) { keep(samples); });
    return numReceived;
}

void AudioTap::keep(MakeASound::ConstChannel samples) noexcept
{
    for (auto sample: samples)
    {
        recent[static_cast<int>(numReceived % recent.size())] = sample;
        ++numReceived;
    }
}

} // namespace Visualizer
