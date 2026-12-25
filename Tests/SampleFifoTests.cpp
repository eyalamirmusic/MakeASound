#include <MakeASound/Realtime/SampleFifo.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Threads/Thread.h>

#include <algorithm>
#include <array>
#include <numeric>
#include <vector>

namespace SampleFifoTests
{
using namespace nano;

using MakeASound::Channel;
using MakeASound::ConstChannel;
using MakeASound::ReadOnlyBuffer;
using MakeASound::SampleFifo;

namespace
{
using Samples = std::vector<float>;

Samples makeRamp(int first, int size)
{
    auto samples = Samples(static_cast<std::size_t>(size));
    std::iota(samples.begin(), samples.end(), static_cast<float>(first));
    return samples;
}

int push(SampleFifo& fifo, const Samples& samples)
{
    return fifo.push({samples.data(), static_cast<int>(samples.size())});
}

Samples popAll(SampleFifo& fifo)
{
    auto popped = Samples {};
    auto total =
        fifo.popAll([&](ConstChannel part)
                    { popped.insert(popped.end(), part.begin(), part.end()); });

    check(total == static_cast<int>(popped.size()));
    return popped;
}

auto tCapacity = test("SampleFifo/roundsItsCapacityUp") = []
{
    check(SampleFifo {0}.getCapacity() == 1);
    check(SampleFifo {5}.getCapacity() == 8);
    check(SampleFifo {8}.getCapacity() == 8);
};

auto tWrapAround = test("SampleFifo/keepsTheOrderAcrossTheWrapAround") = []
{
    auto fifo = SampleFifo {8};

    for (auto round = 0; round < 100; ++round)
    {
        auto samples = makeRamp(round * 5, 5);
        check(push(fifo, samples) == 5);
        check(fifo.getNumAvailable() == 5);
        check(popAll(fifo) == samples);
        check(fifo.getNumAvailable() == 0);
    }
};

auto tPop = test("SampleFifo/popsNoMoreThanItHolds") = []
{
    auto fifo = SampleFifo {8};
    auto popped = std::array<float, 4> {};
    auto destination = Channel {popped.data(), 4};

    push(fifo, makeRamp(1, 6));
    check(fifo.pop(destination) == 4);
    check(popped == std::array {1.f, 2.f, 3.f, 4.f});

    push(fifo, makeRamp(7, 1));
    check(fifo.pop(destination) == 3);
    check(popped == std::array {5.f, 6.f, 7.f, 4.f});
    check(fifo.pop(destination) == 0);
};

auto tOverflow = test("SampleFifo/dropsWhatDoesNotFit") = []
{
    auto fifo = SampleFifo {8};

    check(push(fifo, makeRamp(0, 6)) == 6);
    check(push(fifo, makeRamp(6, 6)) == 2);
    check(push(fifo, makeRamp(12, 6)) == 0);
    check(popAll(fifo) == makeRamp(0, 8));
    check(push(fifo, makeRamp(20, 20)) == 8);
    check(popAll(fifo) == makeRamp(20, 8));
};

auto tDiscard = test("SampleFifo/discardsWhatIsStale") = []
{
    auto fifo = SampleFifo {8};

    push(fifo, makeRamp(0, 20));
    fifo.discard();
    check(fifo.getNumAvailable() == 0);

    push(fifo, makeRamp(50, 3));
    check(popAll(fifo) == makeRamp(50, 3));
};

auto tMono = test("SampleFifo/averagesTheChannels") = []
{
    auto fifo = SampleFifo {4};
    auto left = makeRamp(0, 5);
    auto right = Samples(5, 2.f);
    auto channels = std::array<const float*, 2> {left.data(), right.data()};

    push(fifo, makeRamp(0, 3));
    fifo.discard();

    check(fifo.pushMono(ReadOnlyBuffer {channels.data(), 2, 3, 1}) == 3);
    check(popAll(fifo) == Samples {1.5f, 2.f, 2.5f});
    check(fifo.pushMono(ReadOnlyBuffer {channels.data(), 1, 5}) == 4);
    check(popAll(fifo) == makeRamp(0, 4));
    check(fifo.pushMono(ReadOnlyBuffer {channels.data(), 0, 5}) == 0);
};

auto tThreads = test("SampleFifo/deliversInOrderBetweenTwoThreads") = []
{
    if (!eacp::Platform::hasThreads())
        return;

    constexpr auto total = 1'000'000;
    auto fifo = SampleFifo {1024};
    auto samples = makeRamp(0, total);

    auto producer = eacp::Threads::Thread(
        [&]
        {
            auto position = 0;
            auto blockSize = 1;

            while (position < total)
            {
                auto size = std::min(blockSize, total - position);
                position += fifo.push({samples.data() + position, size});
                blockSize = blockSize % 700 + 13;
            }
        });

    auto numReceived = 0;
    auto isInOrder = true;

    while (numReceived < total)
    {
        fifo.popAll(
            [&](ConstChannel part)
            {
                for (auto sample: part)
                    isInOrder =
                        isInOrder && sample == static_cast<float>(numReceived++);
            });
    }

    producer.join();
    check(isInOrder);
    check(numReceived == total);
};
} // namespace
} // namespace SampleFifoTests
