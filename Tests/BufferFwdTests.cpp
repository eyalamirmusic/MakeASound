#include <MakeASound/Audio/BufferFwd.h>

namespace BufferFwdTests
{
namespace
{
int countSamples(const MakeASound::Buffer& buffer) noexcept;
void fillWithOnes(MakeASound::SampleBuffer<double>& buffer) noexcept;
} // namespace
} // namespace BufferFwdTests

#include <MakeASound/Audio/Buffer.h>

#include <NanoTest/NanoTest.h>

namespace BufferFwdTests
{
using namespace nano;
using MakeASound::Buffer;
using MakeASound::SampleBuffer;

namespace
{
int countSamples(const Buffer& buffer) noexcept
{
    return buffer.getNumChannels() * buffer.getNumSamples();
}

void fillWithOnes(SampleBuffer<double>& buffer) noexcept
{
    for (auto channel: buffer)
        for (auto& sample: channel)
            sample = 1.0;
}

auto tForwardDeclaredBuffer =
    test("BufferFwd/forwardDeclaredBufferIsTheFullType") = []
{
    auto buffer = Buffer {2, 4};

    check(countSamples(buffer) == 8);
};

auto tForwardDeclaredDoubleBuffer =
    test("BufferFwd/forwardDeclaredDoubleBufferIsTheFullType") = []
{
    auto buffer = SampleBuffer<double> {2, 4};

    fillWithOnes(buffer);

    for (auto channel: buffer)
        for (auto sample: channel)
            check(sample == 1.0);
};
} // namespace
} // namespace BufferFwdTests
