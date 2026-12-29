// What the audio thread and the MIDI input thread run must never reach the
// allocator: a malloc behind a lock the OS holds is how a callback misses its
// deadline. These cases pin that for the paths that have no hardware in them - the
// MIDI event/byte conversions, the block buffers, the planar views a callback sees,
// and the facade calls a host makes with nothing open. The live-thread half of the
// question is in RealtimeThreadAllocationTests.cpp.

#include "AllocationProbe.h"

#include <MakeASound/MakeASound.h>
#include <MakeASound/Convolution/MakeASoundConvolution.h>
#include <MakeASound/DSP/MakeASoundDSP.h>
#include <MakeASound/Common/Algorithms.h>
#include <MakeASound/MIDI/MidiParser.h>
#include <MakeASound/MiniAudio/MiniAudioDeviceManager.h>

#include <eacp/Core/Utils/Time.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <vector>

namespace AllocationTests
{
using namespace nano;
using Probe::allocationsIn;

using MakeASound::AudioCallbackInfo;
using MakeASound::Buffer;
using MakeASound::BusLayout;
using MakeASound::DeviceManager;
using MakeASound::Engine;
using MakeASound::MidiBlockSync;
using MakeASound::MidiEvents;
using MakeASound::MidiInputEvent;
using MakeASound::MidiManager;
using MakeASound::MidiMessageView;
using MakeASound::MidiParser;
using MakeASound::MidiTimePoint;
using MakeASound::ProcessContext;
using MakeASound::Processor;
using MakeASound::ProcessSpec;
using MakeASound::SampleFifo;
using MakeASound::Span;
using MakeASound::SPSCQueue;
using MakeASound::MIDI::Event;

// Tests live in an anonymous namespace: NanoTest registers a case by constructing a
// namespace-scope variable, so two files naming one the same way would otherwise
// collide at link time.
namespace
{
auto tProbeWorks = test("Allocations/theProbeItselfSeesTheHeap") = []
{
    // Without this the rest of the file could pass by watching nothing at all.
    //
    // The calls go through volatile pointers: a new/delete pair the optimiser can
    // see both ends of is one it may drop, and Clang does at -O2 - the Release
    // builds on CI were watching an allocation that never happened.
    volatile auto allocate = static_cast<void* (*)(std::size_t)>(::operator new);
    volatile auto release = static_cast<void (*)(void*)>(::operator delete);

    auto* leaked = static_cast<void*>(nullptr);
    auto count = allocationsIn([&] { leaked = allocate(sizeof(int)); });

    release(leaked);

    check(count > 0);
};

auto tEventFactories = test("Allocations/midiEventsAreBuiltOnTheStack") = []
{
    // Every factory, including the SysEx one that copies bytes: the payload is a
    // variant of fixed-size structs, so none of them owns anything.
    auto events = MakeASound::MIDI::Buffer {};
    events.reserve(16);

    auto sysExBytes = std::array<std::uint8_t, 4> {0xF0, 0x7E, 0x09, 0xF7};

    auto count = allocationsIn(
        [&]
        {
            events.clear();
            events.add(Event::noteOn(0, 60, 1.f));
            events.add(Event::noteOff(0, 60, 0.f, 32));
            events.add(Event::controlChange(1, 74, 0.5f));
            events.add(Event::pitchBend(2, -0.25f));
            events.add(Event::channelAftertouch(3, 0.75f));
            events.add(Event::polyAftertouch(4, 64, 0.5f));
            events.add(Event::programChange(5, 12));
            events.add(Event::sysEx(sysExBytes.data(), 4, 16));
        });

    check(count == 0);
    check(events.size() == 8);
};

auto tConvertMidi = test("Allocations/incomingMidiBytesDecodeWithoutTheHeap") = []
{
    // The decode every arriving message goes through, over each status the converter
    // knows plus the ones it rejects.
    auto statuses =
        std::array<std::uint8_t, 8> {0x80, 0x90, 0xA0, 0xB0, 0xC0, 0xD0, 0xE0, 0xF0};

    auto decoded = 0;

    auto count = allocationsIn(
        [&]
        {
            for (auto status: statuses)
            {
                for (auto channel = 0; channel < 16; ++channel)
                {
                    auto bytes = std::array<std::uint8_t, 3> {
                        static_cast<std::uint8_t>(status | channel), 64, 100};

                    if (MakeASound::MIDI::convertMidi(bytes.data(), 3))
                        ++decoded;
                }
            }
        });

    check(count == 0);

    // 0xF0 is the one status with no typed event, so seven of the eight decode.
    check(decoded == 7 * 16);
};

auto tToBytes = test("Allocations/outgoingMidiEventsEncodeWithoutTheHeap") = []
{
    auto sysExBytes = std::array<std::uint8_t, 4> {0xF0, 0x7E, 0x09, 0xF7};

    auto events = MakeASound::MIDI::Buffer {};
    events.reserve(8);
    events.add(Event::noteOn(0, 60, 1.f));
    events.add(Event::noteOff(0, 60, 0.f));
    events.add(Event::controlChange(1, 74, 0.5f));
    events.add(Event::pitchBend(2, -0.25f));
    events.add(Event::channelAftertouch(3, 0.75f));
    events.add(Event::polyAftertouch(4, 64, 0.5f));
    events.add(Event::programChange(5, 12));
    events.add(Event::sysEx(sysExBytes.data(), 4));

    auto bytesWritten = 0;

    auto count = allocationsIn(
        [&]
        {
            for (const auto& event: events)
                bytesWritten += MakeASound::MIDI::toBytes(event).size;
        });

    check(count == 0);
    check(bytesWritten > 0);
};

auto tAccessors = test("Allocations/midiEventAccessorsAreFree") = []
{
    auto event = Event::controlChange(3, 74, 0.5f);
    auto seen = 0;

    auto count = allocationsIn(
        [&]
        {
            if (event.isControlChange())
                ++seen;

            if (event.asControlChange() != nullptr)
                ++seen;

            event.visit([&](const auto&) { ++seen; });
        });

    check(count == 0);
    check(seen == 3);
};

auto tSortByOffset = test("Allocations/midiBuffersSortInPlace") = []
{
    // The insertion sort is the reason a block's events can be ordered inside the
    // callback rather than on the way in.
    auto events = MakeASound::MIDI::Buffer {};
    events.reserve(64);

    for (auto i = 0; i < 64; ++i)
        events.add(Event::noteOn(0, 60, 1.f, (64 - i) * 4));

    auto count = allocationsIn([&] { events.sortByOffset(); });

    check(count == 0);
    check(events[0].sampleOffset <= events[63].sampleOffset);
};

auto tAddFromRoom = test("Allocations/midiBufferMergesIntoRoomItAlreadyHas") = []
{
    auto source = MakeASound::MIDI::Buffer {};
    source.reserve(32);

    for (auto i = 0; i < 32; ++i)
        source.add(Event::noteOn(0, 60 + (i % 12), 1.f, i));

    auto destination = MakeASound::MIDI::Buffer {};
    destination.reserve(96);

    auto count = allocationsIn(
        [&]
        {
            destination.clear();
            destination.addFrom(source);
            destination.addFrom(source);
            destination.addFrom(source);
        });

    check(count == 0);
    check(destination.size() == 96);
};

auto tLongSysExArena =
    test("Allocations/aLongSysExGoesThroughTheArenaOffTheHeap") = []
{
    // Past the inline size a dump is copied into the arena reserved up front;
    // adding, referring, merging, sorting, encoding, overflowing and clearing all
    // stay off the heap, the drop included.
    auto dump = std::vector<std::uint8_t>(4000, 0x11);
    dump.front() = 0xF0;
    dump.back() = 0xF7;

    auto source = MakeASound::MIDI::Buffer {};
    source.reserve(16);
    source.reserveSysEx(10000);

    auto destination = MakeASound::MIDI::Buffer {};
    destination.reserve(16);
    destination.reserveSysEx(10000);

    auto accepted = 0;
    auto wireSize = 0;

    auto count = allocationsIn(
        [&]
        {
            source.clear();
            destination.clear();
            accepted += source.addSysEx(dump.data(), 4000, 8) ? 1 : 0;
            accepted +=
                source.add(Event::sysExReferring(dump.data(), 4000, 2)) ? 1 : 0;
            source.add(Event::noteOn(0, 60, 1.f, 4));
            source.sortByOffset();

            destination.addFrom(source);
            accepted += destination.addSysEx(dump.data(), 4000) ? 1 : 0;

            auto scratch = MakeASound::MIDI::RawBytes {};
            for (const auto& event: destination)
                wireSize += MakeASound::MIDI::wireBytes(event, scratch).size();
        });

    check(count == 0);
    check(accepted == 2 && destination.size() == 3);
    check(destination.sysExDropped() == 1);
    check(wireSize == 8000 + 3);
};

auto tAddFromGrowsOnce =
    test("Allocations/midiBufferMergeGrowsOnceForTheResult") = []
{
    // A merge that outgrows the destination has to allocate - the room is not there.
    // What it must not do is get there by repeated push_back growth: addFrom
    // reserves for the merged size, so the whole thing costs one reallocation (the
    // new block plus the old one released) however far short it started.
    auto source = MakeASound::MIDI::Buffer {};
    source.reserve(1024);

    for (auto i = 0; i < 1024; ++i)
        source.add(Event::noteOn(0, 60, 1.f, i));

    auto destination = MakeASound::MIDI::Buffer {};
    destination.reserve(32);

    for (auto i = 0; i < 32; ++i)
        destination.add(Event::noteOff(0, 60, 0.f, i));

    auto count = allocationsIn([&] { destination.addFrom(source); });

    check(count <= 2);
    check(destination.size() == 1056);
};

// The parser is what every native backend will run on the platform's MIDI
// thread, so all four of its paths - short messages, dump assembly, the
// oversize drop and the stall timeout - are measured under the ban. The buffer
// and the parser are built outside it: the ban counts frees too.

auto tParserShortMessages =
    test("Allocations/theMidiParserDecodesShortMessagesOffTheHeap") = []
{
    auto sysExBuffer = std::array<std::uint8_t, 256> {};
    auto parser = MidiParser {Span<std::uint8_t>(sysExBuffer.data(), 256)};
    parser.setIgnoredTypes(false, false);

    // Running status, a two-byte message, system common, and a realtime byte in
    // the middle of a channel message: every branch except SysEx.
    auto voice =
        std::array<std::uint8_t, 7> {0x90, 0x3C, 0x64, 0x3E, 0x64, 0xC0, 0x01};

    auto system =
        std::array<std::uint8_t, 7> {0xF2, 0x10, 0x20, 0x90, 0x40, 0xF8, 0x64};

    auto delivered = 0;
    auto onMessage = [&delivered](const MidiMessageView&) { ++delivered; };

    auto count = allocationsIn(
        [&]
        {
            auto now = MidiTimePoint {};
            parser.feed(Span<const std::uint8_t>(voice.data(), 7), now, onMessage);
            parser.feed(Span<const std::uint8_t>(system.data(), 7), now, onMessage);
        });

    check(count == 0);
    check(delivered == 6);
};

auto tParserSysEx = test("Allocations/theMidiParserAssemblesSysExOffTheHeap") = []
{
    auto sysExBuffer = std::array<std::uint8_t, 1024> {};
    auto parser = MidiParser {Span<std::uint8_t>(sysExBuffer.data(), 1024)};

    auto opening = std::array<std::uint8_t, 1> {0xF0};
    auto closing = std::array<std::uint8_t, 1> {0xF7};
    auto chunk = std::array<std::uint8_t, 128> {};
    chunk.fill(0x01);

    auto delivered = 0;
    auto onMessage = [&delivered](const MidiMessageView& message)
    { delivered = message.bytes.size(); };

    auto count = allocationsIn(
        [&]
        {
            auto now = MidiTimePoint {};
            parser.feed(Span<const std::uint8_t>(opening.data(), 1), now, onMessage);

            for (auto i = 0; i < 6; ++i)
                parser.feed(
                    Span<const std::uint8_t>(chunk.data(), 128), now, onMessage);

            parser.feed(Span<const std::uint8_t>(closing.data(), 1), now, onMessage);
        });

    check(count == 0);
    check(delivered == 6 * 128 + 2);
};

auto tParserOversizeSysEx =
    test("Allocations/theMidiParserDropsAnOversizeSysExOffTheHeap") = []
{
    // The path a sample dump takes when the port's buffer cannot hold it: the
    // bytes are counted and thrown away, never accumulated.
    auto sysExBuffer = std::array<std::uint8_t, 16> {};
    auto parser = MidiParser {Span<std::uint8_t>(sysExBuffer.data(), 16)};

    auto dump = std::array<std::uint8_t, 512> {};
    dump.fill(0x02);
    dump.front() = 0xF0;
    dump.back() = 0xF7;

    auto delivered = 0;
    auto dropped = 0;
    auto onMessage = [&delivered](const MidiMessageView&) { ++delivered; };
    auto onDropped = [&dropped](int numBytes) { dropped = numBytes; };

    auto count = allocationsIn(
        [&]
        {
            parser.feed(Span<const std::uint8_t>(dump.data(), 512),
                        MidiTimePoint {},
                        onMessage,
                        onDropped);
        });

    check(count == 0);
    check(delivered == 0);
    check(dropped == 512);
};

auto tParserSysExTimeout =
    test("Allocations/theMidiParserAbandonsAStalledSysExOffTheHeap") = []
{
    auto sysExBuffer = std::array<std::uint8_t, 64> {};
    auto parser = MidiParser {Span<std::uint8_t>(sysExBuffer.data(), 64)};
    parser.setSysExTimeout(std::chrono::milliseconds {10});

    auto opening = std::array<std::uint8_t, 3> {0xF0, 0x43, 0x00};

    auto dropped = 0;
    auto onMessage = [](const MidiMessageView&) {};
    auto onDropped = [&dropped](int numBytes) { dropped = numBytes; };

    auto count = allocationsIn(
        [&]
        {
            auto start = MidiTimePoint {};

            parser.feed(Span<const std::uint8_t>(opening.data(), 3),
                        start,
                        onMessage,
                        onDropped);

            // An empty tick a second later is what the owner calls to give up.
            parser.feed(Span<const std::uint8_t> {},
                        start + std::chrono::seconds {1},
                        onMessage,
                        onDropped);
        });

    check(count == 0);
    check(dropped == 3);
};

auto tDrainNoPorts = test("Allocations/drainingWithNoInputOpenTouchesNothing") = []
{
    auto midi = MidiManager {};
    auto events = MidiEvents {};

    auto count = allocationsIn(
        [&]
        {
            events.clear();
            midi.drainMessages(events);
        });

    check(count == 0);
    check(events.empty());
};

auto tBlockSync = test("Allocations/midiBlockSyncStaysOffTheHeap") = []
{
    // Once per audio callback, so this is the one MIDI call the audio thread makes
    // unconditionally - including the first-block path that only stamps offsets.
    auto midi = MidiManager {};
    auto sync = MidiBlockSync {};

    auto count = allocationsIn(
        [&]
        {
            sync.drainForBlock(midi, 512, 48000);
            sync.drainForBlock(midi, 512, 48000);
            sync.reset();
        });

    check(count == 0);
    check(sync.empty());
};

auto tEventsWithinCapacity =
    test("Allocations/midiEventsFillTheCapacityTheyReserved") = []
{
    // MidiEvents reserves at construction precisely so the drain into it is free;
    // filling it to that capacity has to stay that way.
    auto events = MidiEvents {MidiEvents::defaultCapacity};

    auto count = allocationsIn(
        [&]
        {
            events.clear();

            for (auto i = 0; i < MidiEvents::defaultCapacity; ++i)
            {
                auto event = MidiInputEvent {};
                event.portId = 1;
                event.event = Event::noteOn(0, 60, 1.f, i);
                events.raw().add(event);
            }
        });

    check(count == 0);
    check(events.size() == MidiEvents::defaultCapacity);
};

auto tSendClosed = test("Allocations/sendingToAClosedOutputTouchesNothing") = []
{
    // The refusal path: a host that keeps sending while the cable is out must not
    // pay for it, and toBytes runs before the check.
    auto midi = MidiManager {};
    auto error = MakeASound::Error::NoError;

    auto count =
        allocationsIn([&] { error = midi.sendMessage(Event::noteOn(0, 60, 1.f)); });

    check(count == 0);
    check(error == MakeASound::Error::INVALID_USE);
};

auto tCallbackInfo = test("Allocations/audioCallbackInfoIsAllViewsAndInts") = []
{
    // What the facade does around every user callback: compare the shape against the
    // previous block, then hand out referring Buffers over the backend's scratch.
    auto samples = std::array<float, 2 * 128> {};
    float* table[] = {samples.data(), samples.data() + 128};

    auto info = AudioCallbackInfo {};
    info.numOutputs = 2;
    info.outputChannels = table;
    info.numSamples = 128;
    info.sampleRate = 48000;
    info.maxBlockSize = 128;

    auto previous = AudioCallbackInfo {};
    auto changed = false;
    auto written = 0.f;

    auto count = allocationsIn(
        [&]
        {
            changed = previous != info;
            previous = info;

            auto output = info.getOutput();

            for (auto channel: output)
            {
                channel.fill(0.25f);
                written += channel[0];
            }
        });

    check(count == 0);
    check(changed);
    check(written == 0.5f);
};

auto tBufferViews = test("Allocations/bufferSlicesAndOperationsStayOffTheHeap") = []
{
    // Everything a process callback does with a Buffer short of giving it
    // storage: refer, slice, subset, iterate, mix, move.
    auto owner = Buffer {4, 128};
    auto source = Buffer {4, 128};
    auto sum = 0.f;

    auto count = allocationsIn(
        [&]
        {
            auto referring = Buffer {owner.getChannelPointers(), 4, 128};
            auto tail = referring.getSubBuffer(64);
            auto pair = tail.getChannelSubset(2, 2);
            auto single = pair.getSingleChannel(1);

            pair.copyFrom(source);
            pair.addFrom(source, 0.5f);
            single.applyGain(2.f);
            tail.fill(0.25f);
            referring.getSubBuffer(0, 64).clear();

            for (auto channel: referring)
                sum += channel[64];

            auto moved = std::move(single);
            sum += moved[0][0];
        });

    check(count == 0);
    check(sum == 4 * 0.25f + 0.25f);
};

auto tBufferSetSizeReuses = test("Allocations/bufferSetSizeReusesItsCapacity") = []
{
    // The prepare-then-process pattern: size once at the largest shape, then every
    // equal-or-smaller setSize is free.
    auto buffer = Buffer {2, 512};

    auto count = allocationsIn(
        [&]
        {
            buffer.setSize(2, 256);
            buffer.setSize(1, 512);
            buffer.setSize(2, 512);
        });

    check(count == 0);
    check(buffer.getNumSamples() == 512);
};

auto tDoubleBufferSetSizeReuses =
    test("Allocations/doubleBufferSetSizeReusesItsCapacity") = []
{
    auto buffer = MakeASound::SampleBuffer<double> {2, 512};

    auto count = allocationsIn(
        [&]
        {
            buffer.setSize(2, 256);
            buffer.setSize(1, 512);
            buffer.setSize(2, 512);
        });

    check(count == 0);
    check(buffer.getNumSamples() == 512);
};

auto tInsertionSort = test("Allocations/theBlockSortIsInPlace") = []
{
    auto values = MakeASound::Vector<int> {};
    values.reserve(64);

    for (auto i = 0; i < 64; ++i)
        values.add(64 - i);

    auto count =
        allocationsIn([&] { MakeASound::Algorithms::stableInsertionSort(values); });

    check(count == 0);
    check(values[0] == 1);
};

auto tSpscQueue = test("Allocations/theSpscQueueNeverGrows") = []
{
    // The queue a host uses to get parameter changes to the callback: bounded by
    // construction, so both ends stay off the heap.
    auto queue = SPSCQueue<int, 64> {};
    auto moved = 0;

    auto count = allocationsIn(
        [&]
        {
            for (auto i = 0; i < 200; ++i)
            {
                queue.push(i);

                auto out = 0;

                if (queue.pop(out))
                    ++moved;
            }
        });

    check(count == 0);
    check(moved == 200);
};

auto tSampleFifo = test("Allocations/theSampleFifoNeverGrows") = []
{
    auto fifo = SampleFifo {512};
    auto block = Buffer {2, 100};
    auto popped = std::array<float, 100> {};
    auto numConsumed = 0;

    auto count = allocationsIn(
        [&]
        {
            for (auto i = 0; i < 20; ++i)
            {
                fifo.pushMono(block);
                fifo.push(block.getChannel(0));
                fifo.pop({popped.data(), 100});
                fifo.popAll([&](MakeASound::ConstChannel part)
                            { numConsumed += part.size(); });
            }

            for (auto i = 0; i < 20; ++i)
                fifo.pushMono(block);

            fifo.discard();
        });

    check(count == 0);
    check(numConsumed == 2000);
};

auto tProcessContext =
    test("Allocations/aPreparedProcessContextStaysOffTheHeap") = []
{
    // What a host does to the context every block, on a layout with every bus and
    // on one with none, where the accessors hand back the stand-ins.
    auto layout = BusLayout::instrument();
    layout.inputs.add({"Input", 2});
    layout.midiOutputs.add({"MIDI Out"});

    auto full = ProcessContext {};
    full.prepare(layout);

    auto bare = ProcessContext {};
    bare.prepare(BusLayout {});

    auto samples = std::array<float, 2 * 64> {};
    float* table[] = {samples.data(), samples.data() + 64};

    auto inputChannels = 0;
    auto outputChannels = 0;
    auto bareChannels = 0;

    auto count = allocationsIn(
        [&]
        {
            full.clearMidi();
            bare.clearMidi();

            for (auto i = 0; i < 300; ++i)
            {
                full.mainMidiIn().add(Event::noteOn(0, 60, 1.f, 300 - i));
                full.mainMidiOut().add(Event::noteOff(0, 60, 0.f, i));
                bare.mainMidiIn().add(Event::noteOn(0, 60, 1.f, 300 - i));
            }

            full.mainMidiIn().sortByOffset();
            bare.mainMidiIn().sortByOffset();

            full.inputs[0].referTo(table, 2, 64);
            full.outputs[0].referTo(table, 2, 64);
            full.mainOutput().fill(0.5f);

            inputChannels = full.mainInput().getNumChannels();
            outputChannels = full.mainOutput().getNumChannels();
            bareChannels = bare.mainInput().getNumChannels()
                           + bare.mainOutput().getNumChannels();
            bare.mainOutput().clear();
        });

    check(count == 0);
    check(inputChannels == 2);
    check(outputChannels == 2);
    check(bareChannels == 0);
    check(full.mainMidiIn().size() == 300);
    check(full.mainMidiIn()[0].sampleOffset == 1);
    check(samples[0] == 0.5f);
};

struct WritingProcessor : Processor
{
    BusLayout getBusLayout() const override { return BusLayout::instrument(); }

    void prepare(const ProcessSpec&) override {}

    void process(ProcessContext& context) noexcept override
    {
        for (auto channel: context.mainOutput())
            channel.fill(0.25f);

        midiEvents += context.mainMidiIn().size();
    }

    int midiEvents = 0;
};

auto tEngineSteadyState = test("Allocations/engineProcessStaysOffTheHeap") = []
{
    // The first block is dirty and resets; every one after it is the audio
    // thread's steady state, MidiBlockSync's drain included.
    auto devices = DeviceManager {};
    auto midi = MidiManager {};
    auto engine = Engine {devices, midi};
    auto processor = WritingProcessor {};

    auto samples = std::array<float, 3 * 256> {};
    float* table[] = {samples.data(), samples.data() + 256, samples.data() + 512};

    auto info = AudioCallbackInfo {};
    info.numOutputs = 3;
    info.outputChannels = table;
    info.numSamples = 256;
    info.sampleRate = 48000;
    info.maxBlockSize = 256;
    info.dirty = true;

    engine.prepare(processor, 48000, 256);
    engine.process(info);

    info.dirty = false;
    samples.fill(1.f);

    auto count = allocationsIn(
        [&]
        {
            engine.process(info);
            engine.process(info);
        });

    check(count == 0);
    check(samples[0] == 0.25f);
    check(samples[256 + 255] == 0.25f);
    check(samples[512] == 0.f);
    check(processor.midiEvents == 0);
};

auto tEngineMisShaped =
    test("Allocations/engineSilencesAMisShapedBlockOffTheHeap") = []
{
    // A device that re-opened at a new rate and a larger period than the spec:
    // the block is silenced and a restart requested, nothing prepared or grown.
    auto devices = DeviceManager {};
    auto midi = MidiManager {};
    auto engine = Engine {devices, midi};
    auto processor = WritingProcessor {};

    auto samples = std::array<float, 2 * 1024> {};
    float* table[] = {samples.data(), samples.data() + 1024};

    auto info = AudioCallbackInfo {};
    info.numOutputs = 2;
    info.outputChannels = table;
    info.numSamples = 1024;
    info.sampleRate = 44100;
    info.maxBlockSize = 1024;
    info.dirty = true;

    engine.prepare(processor, 48000, 256);
    samples.fill(1.f);

    auto count = allocationsIn(
        [&]
        {
            engine.process(info);
            info.dirty = false;
            engine.process(info);
        });

    check(count == 0);
    check(samples[0] == 0.f);
    check(samples[1024 + 1023] == 0.f);
    check(engine.getSpec().maxBlockSize == 256);
    check(engine.takeRestartRequest());
};

auto tSmootherSteps = test("Allocations/smootherStepsOffTheHeap") = []
{
    auto smoother = MakeASound::Smoother();
    smoother.setSampleRate(48000);
    smoother.setRampTime(0.02f);
    smoother.setTarget(1.f);

    auto buffer = Buffer(2, 256);
    buffer.fill(1.f);

    auto count = allocationsIn(
        [&]
        {
            smoother.next();
            smoother.fill(buffer[0]);
            smoother.setTarget(0.5f);
            smoother.applyGain(buffer);
        });

    check(count == 0);
    check(smoother.isSmoothing());
};

auto tSmootherSettles = test("Allocations/smootherSettlesMidBlockOffTheHeap") = []
{
    auto smoother = MakeASound::Smoother();
    smoother.setSampleRate(48000);
    smoother.setRampTime(0.005f);
    smoother.setTarget(1.f);

    auto buffer = Buffer(2, 512);
    buffer.fill(1.f);

    auto count = allocationsIn([&] { smoother.applyGain(buffer); });

    check(count == 0);
    check(!smoother.isSmoothing());
};

auto tTestSynthBlock = test("Allocations/testSynthBlockStaysOffTheHeap") = []
{
    auto synth = MakeASound::DSP::TestSynth();
    auto spec = ProcessSpec {48000, 256, synth.getBusLayout()};
    synth.prepare(spec);

    auto output = Buffer(2, 256);
    auto context = ProcessContext();
    context.prepare(spec.layout);
    context.mainOutput().referTo(output.getChannelPointers(), 2, 256);

    auto& midi = context.mainMidiIn();
    midi.add(Event::noteOn(0, 60, 1.f, 0));
    midi.add(Event::noteOn(0, 64, 1.f, 64));
    midi.add(Event::noteOff(0, 60, 0.f, 128));
    midi.add(Event::controlChange(0, 123, 0.f, 192));

    auto settings = MakeASound::DSP::TestSynth::Settings {};
    settings.waveform = MakeASound::DSP::Waveform::Saw;
    settings.gain = 0.5f;

    auto count = allocationsIn(
        [&]
        {
            synth.setSettings(settings);
            synth.process(context);
            synth.reset();
        });

    check(count == 0);
};

int allocationsWhenResampling(double targetRate, int numSourceFrames)
{
    constexpr auto sourceRate = 44100.0;

    auto resampler = MakeASound::DSP::SincResampler {sourceRate, targetRate};
    auto source = Buffer {2, numSourceFrames};
    auto target = Buffer {2, resampler.getNumOutputFrames(numSourceFrames)};
    source.fill(0.5f);

    auto count = allocationsIn([&] { resampler.resample(source, target); });

    check(target[1][0] != 0.f);
    return static_cast<int>(count);
}

auto tSincResampler = test("Allocations/sincResamplerStaysOffTheHeap") = []
{
    constexpr auto exactRate = 48000.0;
    constexpr auto interpolatedRate = 48001.0;
    constexpr auto shorterThanTheKernel = 10;

    for (auto targetRate: {exactRate, interpolatedRate})
    {
        check(allocationsWhenResampling(targetRate, 4096) == 0);
        check(allocationsWhenResampling(targetRate, shorterThanTheKernel) == 0);
    }
};

auto tFFT = test("Allocations/fftStaysOffTheHeap") = []
{
    for (auto size: {2, 1024, 2048})
    {
        auto fft = MakeASound::DSP::FFT {size};
        auto spectrum = fft.makeSpectrum();
        auto sum = fft.makeSpectrum();
        auto signals = Buffer {2, size};
        auto magnitudes = Buffer {1, fft.getNumBins()};
        signals[0].fill(0.5f);

        auto count = allocationsIn(
            [&]
            {
                fft.forward(signals[0], spectrum);
                multiplyAdd(spectrum, spectrum, sum);
                getMagnitudes(sum, magnitudes[0]);
                fft.inverse(sum, signals[1]);
            });

        check(count == 0);
        check(magnitudes[0][0] != 0.f);
        check(signals[1][0] != 0.f);
    }
};

void checkConvolverStaysOffTheHeap(
    MakeASound::DSP::ConvolverLatency latency,
    MakeASound::DSP::Detail::PartitionLength partitionLength)
{
    using namespace MakeASound::DSP;

    constexpr auto blockSize = 128;
    constexpr auto numSamples = 1000;

    auto impulseResponse = Buffer {1, numSamples};
    impulseResponse.fill(0.5f);

    auto convolver = Convolver {std::make_shared<const PartitionedImpulseResponse>(
                                    impulseResponse[0], blockSize, partitionLength),
                                latency};
    auto samples = Buffer {1, numSamples};
    samples.fill(0.5f);

    auto count = allocationsIn(
        [&]
        {
            convolver.reset();

            for (auto length: {0, 1, 33, blockSize, 3 * blockSize + 1})
            {
                auto block = samples[0].first(length);
                convolver.process(block, block);
            }
        });

    check(count == 0);
    check(samples[0][3 * blockSize] != 0.5f);
}

auto tConvolver = test("Allocations/convolverStaysOffTheHeap") = []
{
    using MakeASound::DSP::ConvolverLatency;
    using MakeASound::DSP::Detail::PartitionLength;

    for (auto latency: {ConvolverLatency::Zero, ConvolverLatency::OneBlock})
        for (auto partitionLength:
             {PartitionLength::OneBlock, PartitionLength::ThreeBlocks})
            checkConvolverStaysOffTheHeap(latency, partitionLength);
};

auto tTwoStageConvolver = test("Allocations/twoStageConvolverStaysOffTheHeap") = []
{
    using namespace MakeASound::DSP;

    constexpr auto blockSize = 32;
    constexpr auto tailBlockSize = 128;
    constexpr auto numSamples = 1000;

    auto impulseResponse = Buffer {1, numSamples};
    impulseResponse.fill(0.5f);

    auto convolver =
        TwoStageConvolver {std::make_shared<const TwoStageImpulseResponse>(
            impulseResponse[0], blockSize, tailBlockSize)};
    auto samples = Buffer {1, numSamples};
    samples.fill(0.5f);

    auto count = allocationsIn(
        [&]
        {
            convolver.reset();

            for (auto length: {0, 1, 33, tailBlockSize, 3 * tailBlockSize + 1})
            {
                auto block = samples[0].first(length);
                convolver.process(block, block);
            }
        });

    check(count == 0);
    check(samples[0][3 * tailBlockSize] != 0.5f);
};

auto tMultiChannelConvolver =
    test("Allocations/multiChannelConvolverStaysOffTheHeap") = []
{
    using MakeASound::DSP::MultiChannelConvolver;

    constexpr auto blockSize = 32;
    constexpr auto numSamples = 1000;

    for (auto numResponses: {1, 2})
        for (auto numInputs: {1, 2})
            for (auto numOutputs: {1, 2, 3})
            {
                auto response = Buffer {numResponses, numSamples};
                response.fill(0.5f);

                auto convolver = MultiChannelConvolver {
                    response, numInputs, numOutputs, blockSize};
                auto samples = Buffer {3, numSamples};
                samples.fill(0.5f);

                auto count = allocationsIn(
                    [&]
                    {
                        convolver.reset();

                        for (auto length: {0, 1, blockSize, numSamples})
                        {
                            auto block = samples.getSubBuffer(0, length);
                            convolver.process(block, block);
                        }
                    });

                check(count == 0);
                check(samples[0][numSamples - 1] != 0.5f);
            }
};

auto tIRPlayer = test("Allocations/irPlayerSwapsResponsesOffTheHeap") = []
{
    using MakeASound::Convolution::IRPlayer;

    constexpr auto maxBlockSize = 64;
    constexpr auto numSamples = 1000;

    auto makeResponse = [](int numChannels)
    {
        auto audio = Buffer {numChannels, 2 * numSamples};
        audio.fill(0.5f);
        return MakeASound::Files::LoadedAudio {std::move(audio), 44100.0};
    };

    auto player = IRPlayer {};
    player.prepare(48000.0, maxBlockSize, 2, 2);

    auto samples = Buffer {2, numSamples};
    samples.fill(0.5f);

    // Past the fade's end, so that it drops the outgoing convolver too.
    auto countWhilePlaying = [&]
    {
        return allocationsIn(
            [&]
            {
                for (auto call = 0; call < 5; ++call)
                    player.process(samples, samples);
            });
    };

    for (auto numChannels: {1, 2, 0})
    {
        if (numChannels == 0)
            player.clear();
        else
            check(player.load(makeResponse(numChannels)));

        for (auto wait = 0; wait < 10000 && player.isBuilding(); ++wait)
            eacp::Time::sleepMS(1);

        check(!player.isBuilding());
        samples.fill(0.5f);
        check(countWhilePlaying() == 0);
        check(allocationsIn([&] { player.reset(); }) == 0);
    }

    check(samples[0][numSamples - 1] == 0.f);
};

auto tFirstSpectrumOperation =
    test("Allocations/firstSpectrumOperationStaysOffTheHeap") = []
{
    auto spectrum = MakeASound::DSP::Spectrum {17};
    auto sum = MakeASound::DSP::Spectrum {17};
    spectrum.getReal().fill(1.f);

    check(allocationsIn([&] { multiplyAdd(spectrum, spectrum, sum); }) == 0);
    check(sum.getReal()[0] == 1.f);
};

// The miniaudio backend's own callback, reached by opening a duplex stream on
// miniaudio's null backend and stopping it again: what the open sized (the
// channel slices, the scratch, config.maxBlockSize) stays, and onCallback is
// then called directly, from this thread only, with what a backend might hand
// it.
struct NullBackendStream
{
    NullBackendStream()
    {
        manager.autoRecover = false;
        manager.setBackend(MakeASound::Backend::Null);

        // The null devices take any channel count and so report none: two each
        // way is asked for here.
        auto input = std::optional<MakeASound::DeviceInfo> {};
        auto output = std::optional<MakeASound::DeviceInfo> {};

        for (const auto& device: manager.getDevices())
        {
            if (!input && device.name.find("Capture") != std::string::npos)
            {
                input = device;
                input->inputChannels = 2;
            }

            if (!output && device.name.find("Playback") != std::string::npos)
            {
                output = device;
                output->outputChannels = 2;
            }
        }

        if (!input || !output)
            return;

        auto config = MakeASound::StreamConfig {};
        config.input = MakeASound::StreamParameters(*input, true, 2, 0);
        config.output = MakeASound::StreamParameters(*output, false, 2, 0);
        config.sampleRate = 48000;
        config.maxBlockSize = 64;

        manager.callback = [this](AudioCallbackInfo& info)
        {
            ++calls;
            sawStaleInput = false;
            largestCall = std::max(largestCall, info.numSamples);
            reportedMaxBlock = info.maxBlockSize;
            sampleRate = info.sampleRate;
            numOutputs = info.numOutputs;

            for (auto ch = 0; ch < info.numInputs; ++ch)
                for (auto s = 0; s < info.numSamples; ++s)
                    if (info.inputChannels[ch][s] != 0.f)
                        sawStaleInput = true;

            for (auto ch = 0; ch < info.numOutputs; ++ch)
                for (auto s = 0; s < info.numSamples; ++s)
                    info.outputChannels[ch][s] = written;
        };

        opened = manager.start(config) == MakeASound::Error::NoError;
        manager.stop();

        // Whatever the null device's own thread delivered before the stop.
        calls = 0;
        sawStaleInput = false;
        largestCall = 0;
        maxBlock = manager.config.maxBlockSize;
    }

    MakeASound::MiniAudio::DeviceManager manager;
    bool opened = false;
    int maxBlock = 0;

    // Room for however many channels miniaudio negotiated on either side: the
    // interleaved buffers are the device's, wider than the selected slice.
    int channels = 64;
    int calls = 0;
    bool sawStaleInput = false;
    int largestCall = 0;
    int reportedMaxBlock = 0;
    int sampleRate = 0;
    int numOutputs = 0;
    static constexpr auto written = 0.25f;
};

// MAS-0020: a period longer than the stream's maxBlockSize is rejected without
// the audio thread touching the heap (the scratch the open sized never grows):
// the device plays silence for the whole period, and the callback, handed no
// more than the scratch holds, is told the device's maximum is now the period,
// a shape Engine silences and asks a restart for.
auto tMiniAudioLongPeriod =
    test("Allocations/miniaudioCallbackWithALongPeriodStaysOffTheHeap") = []
{
    auto stream = NullBackendStream {};
    check(stream.opened);
    check(stream.maxBlock > 0);

    auto frames = stream.maxBlock * 4 + 1;
    auto input = std::vector<float>(stream.channels * frames, 0.5f);
    auto output = std::vector<float>(stream.channels * frames, 1.f);

    auto count = allocationsIn(
        [&]
        {
            stream.manager.onCallback(
                output.data(), input.data(), static_cast<ma_uint32>(frames));
        });

    check(count == 0);
    check(stream.calls == 1);
    check(stream.largestCall <= stream.maxBlock);
    check(stream.reportedMaxBlock == frames);
    check(!stream.sawStaleInput);

    // Whatever the callback wrote is not played: every selected channel of
    // every frame is silent.
    check(std::count(output.begin(), output.end(), stream.written) == 0);
    check(stream.numOutputs > 0);
    check(std::count(output.begin(), output.end(), 0.f)
          >= stream.numOutputs * frames);

    // Through an Engine prepared at the stream's block: a period of that
    // length plays, and the long one is silenced with a restart requested.
    auto devices = DeviceManager {};
    auto midi = MidiManager {};
    auto engine = Engine {devices, midi};
    auto processor = WritingProcessor {};
    engine.prepare(processor, stream.sampleRate, stream.maxBlock);
    stream.manager.callback = [&](AudioCallbackInfo& info) { engine.process(info); };

    stream.manager.onCallback(
        output.data(), input.data(), static_cast<ma_uint32>(stream.maxBlock));
    check(std::count(output.begin(), output.end(), 0.25f) > 0);
    check(!engine.takeRestartRequest());

    std::fill(output.begin(), output.end(), 1.f);

    count = allocationsIn(
        [&]
        {
            stream.manager.onCallback(
                output.data(), input.data(), static_cast<ma_uint32>(frames));
        });

    check(count == 0);
    check(engine.takeRestartRequest());
    check(std::count(output.begin(), output.end(), 0.25f) == 0);
    check(std::count(output.begin(), output.end(), 0.f)
          >= stream.numOutputs * frames);
};

// MAS-0020: a callback with no input buffer hands the user silence on the
// input channels, not the last block's samples left in the scratch.
auto tMiniAudioNullInput =
    test("Allocations/miniaudioCallbackWithNoInputIsSilent") = []
{
    auto stream = NullBackendStream {};
    check(stream.opened);
    check(stream.maxBlock > 0);

    auto frames = stream.maxBlock;
    auto input = std::vector<float>(stream.channels * frames, 0.5f);
    auto output = std::vector<float>(stream.channels * frames, 0.f);

    stream.manager.onCallback(
        output.data(), input.data(), static_cast<ma_uint32>(frames));
    check(stream.sawStaleInput);

    stream.manager.onCallback(
        output.data(), nullptr, static_cast<ma_uint32>(frames));
    check(stream.calls == 2);
    check(!stream.sawStaleInput);
};
} // namespace
} // namespace AllocationTests
