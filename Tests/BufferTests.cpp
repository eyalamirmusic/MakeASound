// Tests for MakeASound::Buffer, the one planar block type: owning or referring,
// move-only, every slice another Buffer over the same channel table. What is
// worth pinning is the arithmetic it does on the caller's behalf - where each
// channel starts, that an offset lands writes in the right place, that slices
// compose - plus the ownership rules: what a move leaves behind, that copyOf is
// independent, that setSize keeps its capacity, and that the shape survives being
// read off a temporary (the C++20 lifetime case Buffer.h calls out).

#include <MakeASound/Audio/Buffer.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstring>
#include <type_traits>

namespace BufferTests
{
using namespace nano;
using MakeASound::Buffer;
using MakeASound::Channel;
using MakeASound::ConstChannel;
using MakeASound::SampleBuffer;
using MakeASound::Span;

// Tests live in an anonymous namespace: NanoTest registers a case by
// constructing a namespace-scope variable, so two files naming one the same way
// would otherwise collide at link time.
namespace
{
constexpr auto numChannels = 3;
constexpr auto numSamples = 4;

static_assert(!std::is_copy_constructible_v<Buffer>);
static_assert(!std::is_copy_assignable_v<Buffer>);
static_assert(std::is_nothrow_move_constructible_v<Buffer>);
static_assert(std::is_nothrow_move_assignable_v<Buffer>);

// A 3x4 block where channel c, sample s holds c * 10 + s, so any mix-up of
// channel/sample indexing shows up as an obviously wrong number. The storage is
// three separate arrays with a table over them - the layout a host hands over.
struct HostBlock
{
    HostBlock() noexcept
    {
        for (auto channel = 0; channel < numChannels; ++channel)
        {
            for (auto sample = 0; sample < numSamples; ++sample)
                storage[channel][sample] = static_cast<float>(channel * 10 + sample);

            table[channel] = storage[channel].data();
        }
    }

    Buffer view() noexcept { return {table, numChannels, numSamples}; }

    std::array<std::array<float, numSamples>, numChannels> storage {};
    float* table[numChannels] {};
};

Buffer makeOwned()
{
    auto buffer = Buffer {numChannels, numSamples};

    for (auto channel = 0; channel < numChannels; ++channel)
        for (auto sample = 0; sample < numSamples; ++sample)
            buffer[channel][sample] = static_cast<float>(channel * 10 + sample);

    return buffer;
}

// ---------------------------------------------------------------------------
// Shape and ownership
// ---------------------------------------------------------------------------

auto tDefaultEmpty = test("Buffer/defaultConstructedIsEmptyAndOwnsNothing") = []
{
    auto buffer = Buffer {};

    check(buffer.isEmpty());
    check(!buffer.isOwning());
    check(buffer.getNumChannels() == 0);
    check(buffer.getNumSamples() == 0);
    check(buffer.begin() == buffer.end());
};

auto tOwningShape = test("Buffer/owningConstructorAllocatesZeroedChannels") = []
{
    auto buffer = Buffer {numChannels, numSamples};

    check(buffer.isOwning());
    check(!buffer.isEmpty());
    check(buffer.getNumChannels() == numChannels);
    check(buffer.getNumSamples() == numSamples);
    check(buffer.getStartSample() == 0);

    for (auto channel: buffer)
        for (auto sample: channel)
            check(sample == 0.0f);
};

auto tOwningChannelsDistinct =
    test("Buffer/owningChannelsAreDistinctAndAligned") = []
{
    auto buffer = Buffer {numChannels, 5};

    for (auto channel = 1; channel < numChannels; ++channel)
    {
        auto distance = buffer.getChannelPointer(channel)
                        - buffer.getChannelPointer(channel - 1);

        check(distance >= 5);
        check(distance % 16 == 0);
    }
};

auto tReferringShape = test("Buffer/referringConstructorPointsAtTheTable") = []
{
    auto block = HostBlock {};
    auto buffer = block.view();

    check(!buffer.isOwning());
    check(buffer.getNumChannels() == numChannels);
    check(buffer.getNumSamples() == numSamples);
    check(buffer.getChannelPointers() == block.table);

    for (auto channel = 0; channel < numChannels; ++channel)
        check(buffer.getChannelPointer(channel) == block.storage[channel].data());
};

auto tReferringOffset = test("Buffer/referringConstructorAppliesTheStartSample") = []
{
    auto block = HostBlock {};
    auto buffer = Buffer {block.table, numChannels, 2, 1};

    check(buffer.getStartSample() == 1);
    check(buffer.getNumSamples() == 2);

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        check(buffer.getChannelPointer(channel)
              == block.storage[channel].data() + 1);
        check(buffer[channel][0] == static_cast<float>(channel * 10 + 1));
    }
};

auto tAccessorsAgree = test("Buffer/getChannelAndSubscriptAgree") = []
{
    auto block = HostBlock {};
    auto buffer = block.view();

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        check(buffer.getChannel(channel).data() == buffer[channel].data());
        check(buffer.getChannel(channel).data()
              == buffer.getChannelPointer(channel));
        check(buffer.getChannel(channel).size() == numSamples);
    }
};

auto tWritesLand = test("Buffer/writesThroughAChannelLandInTheSource") = []
{
    auto block = HostBlock {};
    auto buffer = block.view();

    buffer[1][2] = 99.0f;
    buffer.getChannel(2)[0] = 77.0f;

    check(block.storage[1][2] == 99.0f);
    check(block.storage[2][0] == 77.0f);
    check(block.storage[0][0] == 0.0f);
};

auto tConstHandsOutConstChannels =
    test("Buffer/constBufferHandsOutConstChannels") = []
{
    auto block = HostBlock {};
    const auto buffer = block.view();

    static_assert(std::is_same_v<decltype(buffer[0]), ConstChannel>);
    static_assert(std::is_same_v<decltype(*buffer.begin()), ConstChannel>);

    check(buffer[2][3] == 23.0f);
};

// ---------------------------------------------------------------------------
// Slicing
// ---------------------------------------------------------------------------

auto tSubBuffer = test("Buffer/subBufferOffsetsEveryChannel") = []
{
    auto block = HostBlock {};
    auto sub = block.view().getSubBuffer(1, 2);

    check(sub.getNumChannels() == numChannels);
    check(sub.getNumSamples() == 2);
    check(sub.getStartSample() == 1);
    check(!sub.isOwning());

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        check(sub.getChannelPointer(channel) == block.storage[channel].data() + 1);
        check(sub[channel][0] == static_cast<float>(channel * 10 + 1));
        check(sub[channel][1] == static_cast<float>(channel * 10 + 2));
    }
};

auto tSubBufferToEnd = test("Buffer/subBufferWithoutALengthRunsToTheEnd") = []
{
    auto block = HostBlock {};
    auto sub = block.view().getSubBuffer(3);

    check(sub.getNumSamples() == 1);
    check(sub[1][0] == 13.0f);
};

auto tSubBufferClamps = test("Buffer/subBufferClampsToItsSource") = []
{
    auto block = HostBlock {};
    auto buffer = block.view();

    check(buffer.getSubBuffer(2, 10).getNumSamples() == 2);
    check(buffer.getSubBuffer(10, 2).getNumSamples() == 0);
    check(buffer.getSubBuffer(-3, 2).getStartSample() == 0);
    check(buffer.getSubBuffer(1, -1).getNumSamples() == 0);
};

auto tSubBuffersCompose = test("Buffer/subBuffersOfSubBuffersAddTheirOffsets") = []
{
    auto block = HostBlock {};
    auto inner = block.view().getSubBuffer(1, 3).getSubBuffer(1, 1);

    check(inner.getStartSample() == 2);
    check(inner.getNumSamples() == 1);
    check(inner[2][0] == 22.0f);
};

auto tChannelSubset = test("Buffer/channelSubsetSkipsTheFirstChannels") = []
{
    auto block = HostBlock {};
    auto subset = block.view().getChannelSubset(1, 2);

    check(subset.getNumChannels() == 2);
    check(subset.getNumSamples() == numSamples);
    check(subset.getChannelPointers() == block.table + 1);
    check(subset[0][0] == 10.0f);
    check(subset[1][0] == 20.0f);
};

auto tChannelSubsetClamps = test("Buffer/channelSubsetClampsToItsSource") = []
{
    auto block = HostBlock {};
    auto buffer = block.view();

    check(buffer.getChannelSubset(2, 5).getNumChannels() == 1);
    check(buffer.getChannelSubset(5, 1).getNumChannels() == 0);
    check(buffer.getChannelSubset(-1, 2).getNumChannels() == 2);
};

auto tSingleChannel = test("Buffer/singleChannelIsAOneChannelSubset") = []
{
    auto block = HostBlock {};
    auto single = block.view().getSingleChannel(2).getSubBuffer(1, 2);

    check(single.getNumChannels() == 1);
    check(single[0][0] == 21.0f);
    check(single[0][1] == 22.0f);
};

// ---------------------------------------------------------------------------
// Sample operations
// ---------------------------------------------------------------------------

auto tClearSubBuffer = test("Buffer/clearOnASubBufferTouchesOnlyItsRange") = []
{
    auto block = HostBlock {};
    block.view().getSubBuffer(1, 2).clear();

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        check(block.storage[channel][0] == static_cast<float>(channel * 10));
        check(block.storage[channel][1] == 0.0f);
        check(block.storage[channel][2] == 0.0f);
        check(block.storage[channel][3] == static_cast<float>(channel * 10 + 3));
    }
};

auto tFillSubset = test("Buffer/fillOnAChannelSubsetTouchesOnlyItsChannels") = []
{
    auto block = HostBlock {};
    block.view().getChannelSubset(1, 1).fill(5.0f);

    check(block.storage[0][0] == 0.0f);
    check(block.storage[1][0] == 5.0f);
    check(block.storage[1][3] == 5.0f);
    check(block.storage[2][0] == 20.0f);
};

auto tCopyIntoSubBuffer = test("Buffer/copyFromFillsASubBuffer") = []
{
    auto block = HostBlock {};
    auto source = Buffer {numChannels, 2};
    source.fill(-1.0f);

    block.view().getSubBuffer(1, 2).copyFrom(source);

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        check(block.storage[channel][0] == static_cast<float>(channel * 10));
        check(block.storage[channel][1] == -1.0f);
        check(block.storage[channel][2] == -1.0f);
        check(block.storage[channel][3] == static_cast<float>(channel * 10 + 3));
    }
};

auto tCopyMismatched = test("Buffer/copyFromStopsAtTheSmallerShape") = []
{
    auto block = HostBlock {};
    auto source = Buffer {1, 2};
    source.fill(-1.0f);

    block.view().copyFrom(source);

    check(block.storage[0][0] == -1.0f);
    check(block.storage[0][1] == -1.0f);
    check(block.storage[0][2] == 2.0f);
    check(block.storage[1][0] == 10.0f);
};

auto tAddFromWithGain = test("Buffer/addFromMixesWithAGain") = []
{
    auto block = HostBlock {};
    auto source = Buffer {numChannels, numSamples};
    source.fill(1.0f);

    block.view().getSubBuffer(2, 2).addFrom(source, 0.5f);

    check(block.storage[1][1] == 11.0f);
    check(block.storage[1][2] == 12.5f);
    check(block.storage[1][3] == 13.5f);
};

auto tApplyGain = test("Buffer/applyGainScalesEverySample") = []
{
    auto block = HostBlock {};
    block.view().getChannelSubset(1, 1).applyGain(2.0f);

    check(block.storage[0][1] == 1.0f);
    check(block.storage[1][1] == 22.0f);
    check(block.storage[2][1] == 21.0f);
};

// ---------------------------------------------------------------------------
// Iteration
// ---------------------------------------------------------------------------

auto tIterates = test("Buffer/iteratesItsChannelsInOrder") = []
{
    auto block = HostBlock {};
    auto buffer = block.view();
    auto index = 0;

    for (auto channel: buffer)
    {
        check(channel.data() == block.storage[index].data());
        check(channel.size() == numSamples);
        ++index;
    }

    check(index == numChannels);
};

auto tTemporarySafe = test("Buffer/channelsOutliveTheTemporaryTheyCameFrom") = []
{
    // The Buffer temporary from view() is what the range-for binds; the iterator
    // keeps the shape by value, so nothing points back at a dead Buffer.
    auto block = HostBlock {};
    auto sum = 0.0f;

    for (auto channel: block.view().getSubBuffer(1, 2))
        for (auto sample: channel)
            sum += sample;

    check(sum == (1 + 2) + (11 + 12) + (21 + 22));
};

// ---------------------------------------------------------------------------
// Moves, copies and resizing
// ---------------------------------------------------------------------------

auto tMoveOwning = test("Buffer/movingAnOwningBufferCarriesItsSamples") = []
{
    auto source = makeOwned();
    auto* firstChannel = source.getChannelPointer(0);

    auto moved = std::move(source);

    check(moved.isOwning());
    check(moved.getChannelPointer(0) == firstChannel);
    check(moved[2][3] == 23.0f);

    check(source.isEmpty());
    check(!source.isOwning());
};

auto tMoveAssignReleases = test("Buffer/moveAssigningOverAnOwnerReleasesIt") = []
{
    auto block = HostBlock {};
    auto target = makeOwned();

    target = block.view();

    check(!target.isOwning());
    check(target.getChannelPointers() == block.table);
    check(target[1][1] == 11.0f);
};

auto tMoveReferring = test("Buffer/movingAReferringBufferCopiesTheView") = []
{
    auto block = HostBlock {};
    auto source = block.view().getSubBuffer(1, 2);
    auto moved = std::move(source);

    check(!moved.isOwning());
    check(moved.getStartSample() == 1);
    check(moved.getNumSamples() == 2);
    check(moved[0][0] == 1.0f);
};

auto tCopyOf = test("Buffer/copyOfIsAnIndependentOwner") = []
{
    auto block = HostBlock {};
    auto copy = Buffer::copyOf(block.view());

    check(copy.isOwning());
    check(copy.getNumChannels() == numChannels);
    check(copy.getNumSamples() == numSamples);
    check(copy[2][3] == 23.0f);

    copy[0][0] = 99.0f;
    check(block.storage[0][0] == 0.0f);
};

auto tSetSizeZeroes = test("Buffer/setSizeZeroesAndReshapes") = []
{
    auto buffer = makeOwned();
    buffer.setSize(2, 8);

    check(buffer.getNumChannels() == 2);
    check(buffer.getNumSamples() == 8);

    for (auto channel: buffer)
        for (auto sample: channel)
            check(sample == 0.0f);
};

auto tSetSizeKeepsCapacity =
    test("Buffer/setSizeToASmallerShapeKeepsItsStorage") = []
{
    auto buffer = Buffer {2, 512};
    auto* storage = buffer.getChannelPointer(0);

    buffer.setSize(2, 256);
    check(buffer.getChannelPointer(0) == storage);

    buffer.setSize(1, 512);
    check(buffer.getChannelPointer(0) == storage);

    buffer.setSize(2, 512);
    check(buffer.getChannelPointer(0) == storage);
};

auto tSetSizeOnReferring = test("Buffer/setSizeOnAReferringBufferMakesItOwning") = []
{
    auto block = HostBlock {};
    auto buffer = block.view();

    buffer.setSize(1, 2);

    check(buffer.isOwning());
    check(buffer.getChannelPointers() != block.table);
    check(buffer[0][0] == 0.0f);
    check(block.storage[0][0] == 0.0f);
};

auto tReferToOnOwning = test("Buffer/referToOnAnOwningBufferDropsItsStorage") = []
{
    auto block = HostBlock {};
    auto buffer = makeOwned();

    buffer.referTo(block.table, numChannels, 2, 2);

    check(!buffer.isOwning());
    check(buffer.getStartSample() == 2);
    check(buffer[1][0] == 12.0f);
};

float sumOf(const Buffer& buffer)
{
    auto sum = 0.0f;

    for (auto channel: buffer)
        for (auto sample: channel)
            sum += sample;

    return sum;
}

auto tReadOnly = test("Buffer/aReadOnlyBufferRefersToAConstTable") = []
{
    auto block = HostBlock {};
    const float* const* table = block.table;

    auto input = MakeASound::ReadOnlyBuffer {table, numChannels, 3, 1};
    const auto& buffer = input.get();

    static_assert(std::is_same_v<decltype(input.get()[0]), ConstChannel>);

    check(!buffer.isOwning());
    check(buffer.getNumChannels() == numChannels);
    check(buffer.getNumSamples() == 3);
    check(buffer.getChannelPointer(2) == block.storage[2].data() + 1);
    check(buffer[1][0] == 11.0f);

    // Samples 1..3 of channels 0, 1, 2: 6 + 36 + 66.
    check(sumOf(input) == 108.0f);
};

static_assert(std::is_same_v<Buffer, SampleBuffer<float>>);
static_assert(!std::is_copy_constructible_v<SampleBuffer<double>>);
static_assert(!std::is_copy_assignable_v<SampleBuffer<double>>);
static_assert(std::is_nothrow_move_constructible_v<SampleBuffer<double>>);
static_assert(std::is_nothrow_move_assignable_v<SampleBuffer<double>>);

constexpr auto notAFloat = 0.1;
static_assert(static_cast<double>(static_cast<float>(notAFloat)) != notAFloat);

struct DoubleHostBlock
{
    DoubleHostBlock() noexcept
    {
        for (auto channel = 0; channel < numChannels; ++channel)
        {
            for (auto sample = 0; sample < numSamples; ++sample)
                storage[channel][sample] = channel * 10 + sample;

            table[channel] = storage[channel].data();
        }
    }

    SampleBuffer<double> view() noexcept { return {table, numChannels, numSamples}; }

    std::array<std::array<double, numSamples>, numChannels> storage {};
    double* table[numChannels] {};
};

auto tDoubleOwning =
    test("SampleBuffer/doubleOwningChannelsAreZeroedAndAligned") = []
{
    auto buffer = SampleBuffer<double> {numChannels, 5};

    check(buffer.isOwning());
    check(buffer.getNumChannels() == numChannels);
    check(buffer.getNumSamples() == 5);

    for (auto channel: buffer)
        for (auto sample: channel)
            check(sample == 0.0);

    for (auto channel = 1; channel < numChannels; ++channel)
    {
        auto distance = buffer.getChannelPointer(channel)
                        - buffer.getChannelPointer(channel - 1);

        check(distance >= 5);
        check(distance % 8 == 0);
    }
};

auto tDoublePrecision = test("SampleBuffer/doubleSamplesKeepTheirPrecision") = []
{
    auto buffer = SampleBuffer<double> {2, numSamples};
    buffer.fill(notAFloat);
    check(buffer[1][3] == notAFloat);

    auto copy = SampleBuffer<double>::copyOf(buffer);
    check(copy[1][3] == notAFloat);

    copy.clear();
    copy.addFrom(buffer);
    check(copy[1][3] == notAFloat);

    copy.fill(1.0);
    copy.applyGain(notAFloat);
    check(copy[1][3] == notAFloat);

    copy.clear();
    buffer.fill(1.0);
    copy.addFrom(buffer, notAFloat);
    check(copy[1][3] == notAFloat);
};

auto tDoubleReferring =
    test("SampleBuffer/doubleReferringConstructorAppliesTheStartSample") = []
{
    auto block = DoubleHostBlock {};
    auto buffer = SampleBuffer<double> {block.table, numChannels, 2, 1};

    check(!buffer.isOwning());
    check(buffer.getStartSample() == 1);
    check(buffer.getNumSamples() == 2);
    check(buffer.getChannelPointers() == block.table);
    check(buffer.getChannelPointer(2) == block.storage[2].data() + 1);
    check(buffer[2][0] == 21.0);

    buffer[1][1] = notAFloat;
    check(block.storage[1][2] == notAFloat);
};

auto tDoubleReferTo =
    test("SampleBuffer/doubleReferToOnAnOwningBufferDropsItsStorage") = []
{
    auto block = DoubleHostBlock {};
    auto buffer = SampleBuffer<double> {numChannels, numSamples};

    buffer.referTo(block.table, numChannels, 2, 2);

    check(!buffer.isOwning());
    check(buffer.getStartSample() == 2);
    check(buffer[1][0] == 12.0);
};

auto tDoubleSetSize = test("SampleBuffer/doubleSetSizeZeroesAndKeepsItsStorage") = []
{
    auto buffer = SampleBuffer<double> {2, 512};
    auto* storage = buffer.getChannelPointer(0);
    buffer.fill(1.0);

    buffer.setSize(2, 256);
    check(buffer.getChannelPointer(0) == storage);
    check(buffer.getNumSamples() == 256);

    for (auto channel: buffer)
        for (auto sample: channel)
            check(sample == 0.0);

    buffer.setSize(2, 512);
    check(buffer.getChannelPointer(0) == storage);
};

auto tDoubleCopyOf = test("SampleBuffer/doubleCopyOfIsAnIndependentOwner") = []
{
    auto block = DoubleHostBlock {};
    auto copy = SampleBuffer<double>::copyOf(block.view());

    check(copy.isOwning());
    check(copy.getNumChannels() == numChannels);
    check(copy.getNumSamples() == numSamples);
    check(copy[2][3] == 23.0);

    copy[0][0] = 99.0;
    check(block.storage[0][0] == 0.0);
};

auto tDoubleMove = test("SampleBuffer/movingADoubleBufferCarriesItsSamples") = []
{
    auto block = DoubleHostBlock {};
    auto source = SampleBuffer<double>::copyOf(block.view());
    auto* firstChannel = source.getChannelPointer(0);

    auto moved = std::move(source);

    check(moved.isOwning());
    check(moved.getChannelPointer(0) == firstChannel);
    check(moved[2][3] == 23.0);
    check(source.isEmpty());
    check(!source.isOwning());

    moved = block.view();

    check(!moved.isOwning());
    check(moved.getChannelPointers() == block.table);
};

auto tDoubleSlices = test("SampleBuffer/doubleSlicesReferToTheirSource") = []
{
    auto block = DoubleHostBlock {};

    auto sub = block.view().getSubBuffer(1, 2);
    check(!sub.isOwning());
    check(sub.getNumSamples() == 2);
    check(sub.getChannelPointer(1) == block.storage[1].data() + 1);

    auto subset = block.view().getChannelSubset(1, 2);
    check(subset.getNumChannels() == 2);
    check(subset.getChannelPointers() == block.table + 1);
    check(subset[1][0] == 20.0);

    auto single = block.view().getSingleChannel(2).getSubBuffer(3);
    check(single.getNumChannels() == 1);
    check(single.getNumSamples() == 1);
    check(single[0][0] == 23.0);
};

auto tDoubleOperations =
    test("SampleBuffer/doubleOperationsTouchOnlyTheirRange") = []
{
    auto block = DoubleHostBlock {};
    auto source = SampleBuffer<double> {numChannels, 1};
    source.fill(2.0);

    block.view().getSubBuffer(0, 1).clear();
    block.view().getSubBuffer(1, 1).copyFrom(source);
    block.view().getSubBuffer(2, 1).addFrom(source, 0.5);
    block.view().getSubBuffer(3, 1).applyGain(2.0);

    check(block.storage[1][0] == 0.0);
    check(block.storage[1][1] == 2.0);
    check(block.storage[1][2] == 13.0);
    check(block.storage[1][3] == 26.0);
};

auto tDoubleIterates = test("SampleBuffer/doubleIteratesMutableAndConst") = []
{
    auto block = DoubleHostBlock {};
    auto buffer = block.view();

    for (auto channel: buffer)
        channel[0] = 1.0;

    const auto& readOnly = buffer;
    auto index = 0;

    static_assert(std::is_same_v<decltype(*buffer.begin()), Span<double>>);
    static_assert(std::is_same_v<decltype(*readOnly.begin()), Span<const double>>);
    static_assert(std::is_same_v<decltype(readOnly[0]), Span<const double>>);

    for (auto channel: readOnly)
    {
        check(channel.data() == block.storage[index].data());
        check(channel.size() == numSamples);
        check(channel[0] == 1.0);
        ++index;
    }

    check(index == numChannels);
};

// ---------------------------------------------------------------------------
// Bulk operations against a scalar reference, bit for bit
// ---------------------------------------------------------------------------

constexpr auto vectorEdgeLengths = std::array {0, 1, 3, 4, 7, 8, 17, 512};
constexpr auto startSamples = std::array {0, 1, 3};
constexpr auto gains = std::array {0.f, 1.f, -1.f, 0.7071f, 3.3f};
constexpr auto guardSamples = 5;

// Float-precision values even for double, so that a double product is exact and
// comes out the same whether or not the compiler fuses it with an add.
template <typename Sample>
SampleBuffer<Sample> makeNoise(int channels, int samples, unsigned int seed)
{
    auto buffer = SampleBuffer<Sample> {channels, samples};

    for (auto channel: buffer)
        for (auto& sample: channel)
        {
            seed = seed * 1664525u + 1013904223u;
            sample = static_cast<float>(seed >> 8) / 8388608.f - 1.f;
        }

    return buffer;
}

// Volatile keeps the compiler from fusing the product into the add.
template <typename Sample>
Sample unfusedMultiplyAdd(Sample target, Sample source, Sample gain)
{
    volatile Sample product = source * gain;
    return target + product;
}

template <typename Sample>
bool haveSameBits(const SampleBuffer<Sample>& a, const SampleBuffer<Sample>& b)
{
    auto bytes = sizeof(Sample) * static_cast<std::size_t>(a.getNumSamples());

    for (auto channel = 0; channel < a.getNumChannels(); ++channel)
        if (std::memcmp(
                a.getChannelPointer(channel), b.getChannelPointer(channel), bytes)
            != 0)
            return false;

    return true;
}

// Runs an operation on a slice with one channel and a few samples beyond what
// its source has, and compares the whole block, so a write outside the shared
// shape shows as well.
template <typename Sample, typename Operation, typename Reference>
void checkAgainstScalar(Operation operation, Reference reference)
{
    constexpr auto sourceChannels = 2;
    constexpr auto targetChannels = 3;

    for (auto length: vectorEdgeLengths)
        for (auto start: startSamples)
        {
            auto total = start + length + guardSamples;
            auto actual = makeNoise<Sample>(targetChannels, total, 1u);
            auto expected = SampleBuffer<Sample>::copyOf(actual);
            auto source = makeNoise<Sample>(sourceChannels, length + 1, 2u);

            for (auto channel = 0; channel < sourceChannels; ++channel)
                for (auto i = 0; i < length; ++i)
                {
                    auto& sample = expected[channel][start + i];
                    sample = reference(sample, source[channel][i + 1]);
                }

            auto target = actual.getSubBuffer(start);
            operation(target, source.getSubBuffer(1), length);

            check(haveSameBits(actual, expected));
        }
}

template <typename Sample>
void checkBulkOperations()
{
    using Block = SampleBuffer<Sample>;

    for (auto gainValue: gains)
    {
        auto gain = static_cast<Sample>(gainValue);

        checkAgainstScalar<Sample>(
            [gain](Block& target, const Block& source, int)
            { target.addFrom(source, gain); },
            [gain](Sample target, Sample source)
            { return unfusedMultiplyAdd(target, source, gain); });

        checkAgainstScalar<Sample>(
            [gain](Block& target, const Block& source, int length)
            {
                target.getChannelSubset(0, source.getNumChannels())
                    .getSubBuffer(0, length)
                    .applyGain(gain);
            },
            [gain](Sample target, Sample) { return target * gain; });
    }

    checkAgainstScalar<Sample>([](Block& target, const Block& source, int)
                               { target.copyFrom(source); },
                               [](Sample, Sample source) { return source; });

    checkAgainstScalar<Sample>(
        [](Block& target, const Block& source, int length)
        {
            target.getChannelSubset(0, source.getNumChannels())
                .getSubBuffer(0, length)
                .clear();
        },
        [](Sample, Sample) { return Sample {0}; });
}

auto tBulkFloat = test("Buffer/bulkOperationsMatchAScalarLoop") = []
{ checkBulkOperations<float>(); };

auto tBulkDouble = test("SampleBuffer/doubleBulkOperationsMatchAScalarLoop") = []
{ checkBulkOperations<double>(); };

auto tBulkInPlace = test("Buffer/aBufferIsItsOwnSource") = []
{
    auto buffer = makeNoise<float>(2, 17, 1u);
    auto original = Buffer::copyOf(buffer);

    buffer.copyFrom(buffer);
    check(haveSameBits(buffer, original));

    buffer.addFrom(buffer);
    original.applyGain(2.f);
    check(haveSameBits(buffer, original));
};

auto tCopyOverlapping = test("Buffer/copyFromAnOverlappingSliceMovesTheSamples") = []
{
    constexpr auto length = 17;
    constexpr auto shift = 3;

    auto original = makeNoise<float>(1, length + shift, 1u);

    auto later = Buffer::copyOf(original);
    later.getSubBuffer(shift).copyFrom(later);

    auto earlier = Buffer::copyOf(original);
    earlier.copyFrom(earlier.getSubBuffer(shift));

    for (auto i = 0; i < length; ++i)
    {
        check(later[0][i + shift] == original[0][i]);
        check(earlier[0][i] == original[0][i + shift]);
    }
};

template <typename Sample>
void checkEmptyShapes()
{
    auto operateOn =
        [](SampleBuffer<Sample>& target, const SampleBuffer<Sample>& source)
    {
        target.clear();
        target.fill(Sample {1});
        target.applyGain(Sample {2});
        target.copyFrom(source);
        target.addFrom(source);
        target.addFrom(source, Sample {2});
    };

    Sample* nullChannels[] {nullptr, nullptr};
    auto noTable = SampleBuffer<Sample> {};
    auto noSamples = SampleBuffer<Sample> {nullChannels, 2, 0};
    auto full = makeNoise<Sample>(2, 8, 1u);

    operateOn(noTable, full);
    operateOn(noSamples, full);

    auto untouched = SampleBuffer<Sample>::copyOf(full);

    for (auto* source: {&noTable, &noSamples})
    {
        full.copyFrom(*source);
        full.addFrom(*source);
        full.addFrom(*source, Sample {2});
    }

    check(haveSameBits(full, untouched));
}

auto tEmptyShapes = test("Buffer/operationsAcceptEmptyAndNullChannels") = []
{
    checkEmptyShapes<float>();
    checkEmptyShapes<double>();
};
} // namespace
} // namespace BufferTests
