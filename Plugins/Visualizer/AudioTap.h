#pragma once

#include <MakeASound/GPU/MakeASoundGPU.h>

#include <algorithm>
#include <atomic>
#include <cstdint>

namespace Visualizer
{

// The plug-in's mono signal, from the audio thread to any number of editors.
class AudioTap
{
public:
    AudioTap();

    // Any thread.
    void setSampleRate(double newRate) noexcept;
    double getSampleRate() const noexcept;

    // Audio thread.
    void push(const MakeASound::Buffer& audio) noexcept;

    // Message thread. Counts every sample received so far.
    std::int64_t getPosition() noexcept;

    // Message thread. Passes what came after the position to consume(ConstChannel),
    // oldest first, and moves the position past it. Returns the number of samples.
    template <typename Consume>
    int read(std::int64_t& position, Consume&& consume)
    {
        auto end = getPosition();
        auto start = std::max(position, end - recent.size());
        auto total = static_cast<int>(end - start);

        while (start < end)
        {
            auto offset = static_cast<int>(start % recent.size());
            auto size = static_cast<int>(
                std::min<std::int64_t>(end - start, recent.size() - offset));
            consume(MakeASound::ConstChannel {recent.data() + offset, size});
            start += size;
        }

        position = end;
        return total;
    }

private:
    void keep(MakeASound::ConstChannel samples) noexcept;

    MakeASound::SampleFifo fifo;
    std::atomic<double> sampleRate;
    MakeASound::Vector<float> recent;
    std::int64_t numReceived = 0;
};

} // namespace Visualizer
