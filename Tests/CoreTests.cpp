// MakeASoundCoreTests: an executable that links MakeASoundCore and nothing else of
// ours, so it is the check that the core stands on its own. A core TU that reached
// for a device symbol would fail this link, and Tests/CMakeLists.txt fails the
// configure if the core's link closure ever names a backend. The cases touch each
// part of the vocabulary once; the behaviour is pinned in MakeASoundTests.

#include <MakeASound/MakeASoundCore.h>
#include <MakeASound/Common/Algorithms.h>
#include <MakeASound/Common/Clock.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <utility>
#include <vector>

using namespace nano;

namespace
{
auto bufferCase = test("Core/Buffer") = []
{
    auto buffer = MakeASound::Buffer {2, 8};
    buffer.fill(0.5f);
    buffer.applyGain(2.0f);

    check(buffer.getNumChannels() == 2);
    check(buffer.getNumSamples() == 8);
    check(buffer.getChannelPointer(1)[7] == 1.0f);

    auto tail = buffer.getSubBuffer(4);
    tail.clear();

    check(buffer.getChannelPointer(0)[3] == 1.0f);
    check(buffer.getChannelPointer(0)[4] == 0.0f);
};

auto messageThreadPtrCase = test("Core/MessageThreadPtr/reapFreesOnlyUnowned") = []
{
    auto ptr = MakeASound::makeMessageThreadPtr<int>(3);
    auto freed = std::weak_ptr<int>(ptr);

    check(MakeASound::reapMessageThreadPtrsNow() == 0);

    ptr.reset();
    check(!freed.expired());
    check(MakeASound::reapMessageThreadPtrsNow() == 1);
    check(freed.expired());
};

auto clearChannelsCase =test("Core/Buffer/clearChannelsSkipsNullChannels") = []
{
    auto left = std::array {1.0f, 1.0f, 1.0f};
    auto right = std::array {2.0f, 2.0f, 2.0f};
    auto table = std::array<float*, 3> {left.data(), nullptr, right.data()};

    MakeASound::clearChannels(table.data(), 3, 2);

    check(left[0] == 0.0f && left[1] == 0.0f && left[2] == 1.0f);
    check(right[0] == 0.0f && right[1] == 0.0f && right[2] == 2.0f);

    MakeASound::clearChannels(table.data(), 3, -1);
    check(left[2] == 1.0f);

    MakeASound::clearChannels(nullptr, 2, 2);
};

auto tempoCase = test("Core/Playhead/tempoAndBarMaths") = []
{
    using namespace MakeASound;

    check(quartersPerBar(4, 4) == 4.0);
    check(quartersPerBar(6, 8) == 3.0);
    check(quartersPerBar(7, 16) == 1.75);
    check(quartersPerBar(0, 0) == 4.0);

    check(barStartFor(0.0, 4.0) == 0.0);
    check(barStartFor(9.5, 4.0) == 8.0);
    check(barStartFor(3.0, 3.0) == 3.0);
    check(barStartFor(3.0 - 1e-12, 3.0) == 3.0);
    check(barStartFor(-0.5, 4.0) == -4.0);
    check(barIndexFor(12.0, 4.0) == 3.0);
    check(barIndexFor(11.99, 4.0) == 2.0);

    check(samplesPerQuarter(48000.0, 120.0) == 24000.0);
    check(samplesPerQuarter(0.0, 120.0) == 0.0);
    check(samplesPerQuarter(48000.0, 0.0) == 0.0);

    check(secondsToQuarters(1.5, 120.0) == 3.0);
    check(quartersToSeconds(3.0, 120.0) == 1.5);
    check(quartersToSeconds(3.0, 0.0) == 0.0);

    static_assert(quartersPerBar(3, 4) == 3.0);
    static_assert(samplesPerQuarter(44100.0, 60.0) == 44100.0);
};

auto midiCase = test("Core/MIDI") = []
{
    auto events = MakeASound::MIDI::Buffer {};
    events.push_back(MakeASound::MIDI::Event::noteOff(0, 60, 0.0f, 5));
    events.push_back(MakeASound::MIDI::Event::noteOn(0, 64, 1.0f, 2));
    events.sortByOffset();

    check(events[0].isNoteOn());
    check(events[1].isNoteOff());

    auto bytes = MakeASound::MIDI::toBytes(events[0]);
    auto parsed = MakeASound::MIDI::convertMidi(bytes.begin(), bytes.size);

    check(parsed.has_value());
    check(parsed->asNoteOn() != nullptr);
    check(parsed->asNoteOn()->pitch == 64);
};

auto midiValuesCase = test("Core/MIDI/sevenBitValuesKeepTheirEdges") = []
{
    using namespace MakeASound::MIDI;

    check(from7Bit(0) == 0.f);
    check(from7Bit(127) == 1.f);
    check(from7Bit(254) == 2.f);
    check(clampedFrom7Bit(-5) == 0.f);
    check(clampedFrom7Bit(200) == 1.f);

    check(to7Bit(0.f) == 0);
    check(to7Bit(1.f) == 127);
    check(to7Bit(0.5f) == 64);
    check(to7Bit(-1.f) == 0);
    check(to7Bit(2.f) == 127);

    for (auto value = 0; value <= 127; ++value)
        check(to7Bit(from7Bit(value)) == value);
};

auto bendValuesCase = test("Core/MIDI/bendValuesKeepTheirEdges") = []
{
    using namespace MakeASound::MIDI;

    check(bendFrom14Bit(0) == -1.f);
    check(bendFrom14Bit(8192) == 0.f);
    check(bendFrom14Bit(16383) == 8191.f / 8192.f);
    check(bendFromBytes(0x7F, 0x7F) == 8191.f / 8192.f);
    check(bendFromBytes(0xFF, 0xC0) == bendFromBytes(0x7F, 0x40));
    check(bendFromBytes(0, 0x40) == 0.f);

    check(bendTo14Bit(-1.f) == 0);
    check(bendTo14Bit(0.f) == 8192);
    check(bendTo14Bit(1.f) == 16383);
    check(bendTo14Bit(-2.f) == 0);
    check(bendTo14Bit(2.f) == 16383);

    auto top = bendToBytes(1.f);
    check(top.lsb == 0x7F && top.msb == 0x7F);

    auto centre = bendToBytes(0.f);
    check(centre.lsb == 0 && centre.msb == 0x40);

    for (auto raw = 0; raw <= 16383; ++raw)
        check(bendTo14Bit(bendFrom14Bit(raw)) == raw);
};

auto channelBytesCase = test("Core/MIDI/channelMessageBytesSkipSysEx") = []
{
    using namespace MakeASound::MIDI;

    auto bend = channelMessageBytes(Event::pitchBend(2, 0.f));
    check(bend.has_value() && bend->size == 3);
    check(bend->data[0] == 0xE2 && bend->data[1] == 0 && bend->data[2] == 0x40);

    auto program = channelMessageBytes(Event::programChange(0, 5));
    check(program.has_value() && program->size == 2);

    auto dump = std::array<std::uint8_t, 3> {0xF0, 0x01, 0xF7};
    check(!channelMessageBytes(Event::sysEx(dump.data(), 3)).has_value());
};

auto checkedSysExCase = test("Core/MIDI/checkedSysExRefusesWhatCannotBeOne") = []
{
    using namespace MakeASound::MIDI;

    auto dump = std::array<std::uint8_t, 3> {0xF0, 0x01, 0xF7};

    check(!Event::checkedSysExReferring(nullptr, 3).has_value());
    check(!Event::checkedSysExReferring(dump.data(), 0).has_value());
    check(!Event::checkedSysExReferring(dump.data(), 0x80000000u).has_value());

    auto event = Event::checkedSysExReferring(dump.data(), 3, 7);
    check(event.has_value() && event->sampleOffset == 7);
    check(event->asSysEx() != nullptr && event->asSysEx()->size == 3);
};

// SysEx past the inline size lives in the buffer's arena: copied in, dropped and
// counted when it does not fit, and carried correctly by copies and moves.
std::vector<std::uint8_t> sysExDump(int size, int seed = 0)
{
    auto dump = std::vector<std::uint8_t>(static_cast<std::size_t>(size));

    for (auto i = 0; i < size; ++i)
        dump[static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((i + seed) & 0x7f);

    dump.front() = 0xf0;
    dump.back() = 0xf7;
    return dump;
}

bool holds(const MakeASound::MIDI::Event& event,
           const std::vector<std::uint8_t>& bytes)
{
    const auto* sysEx = event.asSysEx();
    return sysEx != nullptr && sysEx->size == static_cast<int>(bytes.size())
           && std::equal(bytes.begin(), bytes.end(), sysEx->begin(), sysEx->end());
}

auto sysExSizeCase = test("Core/MIDI/aLongSysExKeepsTheEventSmall") = []
{
    // The inline payload plus its size: an address takes no extra room.
    static_assert(sizeof(MakeASound::MIDI::SysEx)
                  == MakeASound::MIDI::SysEx::inlineBytes + sizeof(int));
    check(sizeof(MakeASound::MIDI::Event) <= 48);
};

auto sysExInlineCase = test("Core/MIDI/aShortSysExNeverTouchesTheArena") = []
{
    auto buffer = MakeASound::MIDI::Buffer {};
    auto shortOne = sysExDump(MakeASound::MIDI::SysEx::inlineBytes);

    check(buffer.addSysEx(shortOne.data(), static_cast<int>(shortOne.size()), 3));
    check(buffer.add(MakeASound::MIDI::Event::sysExReferring(
        shortOne.data(), static_cast<int>(shortOne.size()))));

    check(buffer.size() == 2 && buffer.sysExCapacity() == 0);
    check(buffer.sysExUsed() == 0 && buffer.sysExDropped() == 0);
    check(holds(buffer[0], shortOne) && buffer[0].asSysEx()->isInline());
    check(buffer[0].sampleOffset == 3 && buffer[0].channel == -1);
    check(holds(buffer[1], shortOne));
};

auto sysExArenaCase = test("Core/MIDI/aLongSysExIsCopiedIntoTheArena") = []
{
    auto buffer = MakeASound::MIDI::Buffer {};
    buffer.reserveAtLeast(8);
    buffer.reserveSysEx(1000);

    auto first = sysExDump(300, 1);
    auto second = sysExDump(200, 2);

    check(buffer.addSysEx(first.data(), static_cast<int>(first.size()), 7));
    check(buffer.add(MakeASound::MIDI::Event::sysExReferring(
        second.data(), static_cast<int>(second.size()), 2)));
    buffer.add(MakeASound::MIDI::Event::noteOn(0, 60, 1.f, 1));

    check(buffer.size() == 3 && buffer.sysExUsed() == 500);

    // Copies: the sources may go.
    const auto* firstBytes = buffer[0].asSysEx()->bytes();
    check(firstBytes != first.data()
          && buffer[1].asSysEx()->bytes() != second.data());

    auto firstCopy = first;
    auto secondCopy = second;
    first.assign(first.size(), 0);
    second.assign(second.size(), 0);

    check(holds(buffer[0], firstCopy) && buffer[0].sampleOffset == 7);
    check(holds(buffer[1], secondCopy) && buffer[1].sampleOffset == 2);
    check(!buffer[0].asSysEx()->isInline());

    // Sorting moves the events, not the bytes.
    buffer.sortByOffset();
    check(buffer[0].isNoteOn() && holds(buffer[1], secondCopy));
    check(holds(buffer[2], firstCopy) && buffer[2].asSysEx()->bytes() == firstBytes);

    // Raw encoding refuses a long one rather than truncate it; wireBytes has it
    // whole.
    check(MakeASound::MIDI::toBytes(buffer[2]).size == 0);

    auto scratch = MakeASound::MIDI::RawBytes {};
    auto wire = MakeASound::MIDI::wireBytes(buffer[2], scratch);
    check(wire.size() == 300 && wire.data() == firstBytes);

    auto note = MakeASound::MIDI::wireBytes(buffer[0], scratch);
    check(note.size() == 3 && note[0] == 0x90);

    check(MakeASound::MIDI::toString(buffer[2]).rfind("SysEx [F0 02 03", 0) == 0);
};

auto sysExOverflowCase = test("Core/MIDI/aFullArenaDropsAndCounts") = []
{
    auto buffer = MakeASound::MIDI::Buffer {};
    buffer.reserveAtLeast(8);
    buffer.reserveSysEx(500);

    auto dump = sysExDump(300);

    check(buffer.addSysEx(dump.data(), static_cast<int>(dump.size())));
    check(!buffer.addSysEx(dump.data(), static_cast<int>(dump.size())));
    check(!buffer.add(MakeASound::MIDI::Event::sysExReferring(
        dump.data(), static_cast<int>(dump.size()))));

    // Short events still go in.
    check(buffer.add(MakeASound::MIDI::Event::noteOn(0, 60, 1.f)));
    check(buffer.addSysEx(dump.data(), 8));

    check(buffer.size() == 3 && buffer.sysExDropped() == 2);
    check(buffer.sysExUsed() == 300 && buffer.sysExCapacity() == 500);

    // Nothing to copy: refused, but not a drop for want of room.
    check(!buffer.addSysEx(nullptr, 300) && !buffer.addSysEx(dump.data(), 0));
    check(buffer.sysExDropped() == 2);

    // An unreserved buffer has no arena at all.
    auto bare = MakeASound::MIDI::Buffer {};
    check(!bare.addSysEx(dump.data(), static_cast<int>(dump.size())));
    check(bare.empty() && bare.sysExDropped() == 1);

    buffer.clear();
    check(buffer.empty() && buffer.sysExUsed() == 0 && buffer.sysExDropped() == 0);
    check(buffer.addSysEx(dump.data(), static_cast<int>(dump.size())));
    check(holds(buffer[0], dump));
};

auto sysExCopyCase = test("Core/MIDI/copiesAndMovesKeepALongSysExValid") = []
{
    auto dump = sysExDump(400, 3);
    auto copied = MakeASound::MIDI::Buffer {};
    const std::uint8_t* original = nullptr;

    {
        auto source = MakeASound::MIDI::Buffer {};
        source.reserveSysEx(1000);
        source.add(MakeASound::MIDI::Event::noteOn(0, 60, 1.f));
        source.addSysEx(dump.data(), static_cast<int>(dump.size()), 9);
        source.add(MakeASound::MIDI::Event::sysExReferring(dump.data(), 400));
        original = source[1].asSysEx()->bytes();

        // A copy has its own arena; the source's goes with it.
        copied = source;
        auto constructed = MakeASound::MIDI::Buffer(source);
        check(constructed[1].asSysEx()->bytes() != original);
        check(holds(constructed[1], dump) && holds(constructed[2], dump));
        check(constructed.sysExUsed() == 800);

        // A move keeps the storage, so the events still point at it.
        auto moved = std::move(source);
        check(moved[1].asSysEx()->bytes() == original && holds(moved[1], dump));
        check(source.sysExUsed() == 0);

        auto assigned = MakeASound::MIDI::Buffer {};
        assigned = std::move(moved);
        check(assigned[1].asSysEx()->bytes() == original);
    }

    check(copied.size() == 3 && copied.sysExUsed() == 800);
    check(copied[1].asSysEx()->bytes() != original);
    check(holds(copied[1], dump) && copied[1].sampleOffset == 9);
    check(holds(copied[2], dump));

    // addFrom copies into the destination's arena, and drops what does not fit.
    auto merged = MakeASound::MIDI::Buffer {};
    merged.reserveSysEx(500);
    merged.addFrom(copied);
    check(merged.size() == 2 && merged.sysExDropped() == 1);
    check(holds(merged[1], dump)
          && merged[1].asSysEx()->bytes() != copied[1].asSysEx()->bytes());

    // Growing the arena keeps what it holds.
    merged.reserveSysEx(5000);
    check(merged.sysExCapacity() == 5000 && holds(merged[1], dump));
    merged.reserveSysEx(10);
    check(merged.sysExCapacity() == 5000);
};

auto sysExContextCase = test("Core/MIDI/aPreparedContextGivesEachBusAnArena") = []
{
    auto context = MakeASound::ProcessContext {};
    auto layout = MakeASound::BusLayout::instrument();
    layout.midiOutputs.add({"MIDI Out"});
    context.prepare(layout);

    constexpr auto arena = MakeASound::ProcessContext::defaultSysExCapacity;
    check(context.midiIn[0].sysExCapacity() == arena);
    check(context.midiOut[0].sysExCapacity() == arena);

    auto dump = sysExDump(arena);
    check(context.midiIn[0].addSysEx(dump.data(), arena));
    check(!context.midiIn[0].addSysEx(dump.data(), 40));

    context.clearMidi();
    check(context.midiIn[0].sysExUsed() == 0
          && context.midiIn[0].sysExDropped() == 0);
};

auto parserCase = test("Core/MidiParser") = []
{
    auto parser = MakeASound::MidiParser {};
    auto noteOn = std::array<std::uint8_t, 3> {0x90, 60, 100};
    auto bytes = MakeASound::Span<const std::uint8_t>(noteOn.data(), 3);
    auto count = 0;

    parser.feed(bytes,
                MakeASound::MidiTimePoint {},
                [&](const MakeASound::MidiMessageView&) { ++count; });

    check(count == 1);
};

// A processor run by hand over a context prepared for its layout, the way a host
// of either kind drives one.
struct Halve : MakeASound::Processor
{
    void prepare(const MakeASound::ProcessSpec& specToUse) override
    {
        spec = specToUse;
    }

    void process(MakeASound::ProcessContext& context) noexcept override
    {
        context.mainOutput().copyFrom(context.mainInput());
        context.mainOutput().applyGain(0.5f);
    }

    MakeASound::ProcessSpec spec;
};

auto processCase = test("Core/ProcessSpec") = []
{
    auto processor = Halve {};
    auto spec = MakeASound::ProcessSpec {48000.0, 16, processor.getBusLayout()};
    processor.prepare(spec);

    check(processor.spec == spec);
    check(spec.roundedSampleRate() == 48000);

    auto context = MakeASound::ProcessContext {};
    context.prepare(spec.layout);

    auto input = MakeASound::Buffer {2, spec.maxBlockSize};
    auto output = MakeASound::Buffer {2, spec.maxBlockSize};
    input.fill(1.0f);

    context.inputs[0].referTo(input.getChannelPointers(), 2, spec.maxBlockSize);
    context.outputs[0].referTo(output.getChannelPointers(), 2, spec.maxBlockSize);
    processor.process(context);

    check(output.getChannelPointer(1)[15] == 0.5f);
};

bool near(float a, float b)
{
    return a - b < 1e-5f && b - a < 1e-5f;
}

auto parameterChangesCase = test("Core/ParameterChanges") = []
{
    using MakeASound::ParameterChange;

    auto context = MakeASound::ProcessContext {};
    context.prepare({}, 16, 8);
    auto& changes = context.paramChanges;

    check(changes.empty());
    check(changes.capacity() >= 8);

    changes.add(ParameterChange {.index = 1, .sampleOffset = 20, .value = 0.9f});
    changes.add(ParameterChange {
        .index = 0, .sampleOffset = 4, .value = 1.f, .rampSamples = 8});
    changes.add(ParameterChange {.index = 1, .sampleOffset = 4, .value = 0.1f});
    changes.add(ParameterChange {
        .index = 0, .sampleOffset = 20, .value = 0.2f, .previousValue = 1.f});
    changes.sortByOffset();

    check(changes[0].index == 0 && changes[0].sampleOffset == 4);
    check(changes[1].index == 1 && changes[1].sampleOffset == 4);
    check(changes[2].index == 1 && changes[2].sampleOffset == 20);
    check(changes[3].index == 0 && changes[3].sampleOffset == 20);

    check(near(changes[0].valueAt(4), 0.f));
    check(near(changes[0].valueAt(8), 0.5f));
    check(near(changes[0].valueAt(12), 1.f));

    check(near(changes.valueAt(0, 0, 0.7f), 0.f));
    check(near(changes.valueAt(0, 6, 0.7f), 0.25f));
    check(near(changes.valueAt(0, 19, 0.7f), 1.f));
    check(near(changes.valueAt(0, 25, 0.7f), 0.2f));
    check(near(changes.valueAt(1, 10, 0.7f), 0.1f));
    check(near(changes.valueAt(2, 10, 0.7f), 0.7f));
};

// The walks a host without ramps and a plugin's own process split a block by: a
// ramp cut short by its parameter's next change, one ending past the block, and
// a change past the block's end landing on its last sample.
MakeASound::ParameterChanges walkedChanges()
{
    using MakeASound::ParameterChange;

    auto changes = MakeASound::ParameterChanges {};
    changes.add(ParameterChange {.index = 0, .sampleOffset = 2, .value = 0.5f});
    changes.add(ParameterChange {
        .index = 1, .sampleOffset = 4, .value = 1.f, .rampSamples = 8});
    changes.add(ParameterChange {
        .index = 1, .sampleOffset = 8, .value = 0.2f, .previousValue = 0.5f});
    changes.add(ParameterChange {.index = 0,
                                 .sampleOffset = 12,
                                 .value = 0.9f,
                                 .rampSamples = 8,
                                 .previousValue = 0.5f});
    changes.add(ParameterChange {.index = 2, .sampleOffset = 20, .value = 0.3f});
    return changes;
}

auto parameterSpansCase = test("Core/ParameterChangesSpans") = []
{
    const auto changes = walkedChanges();

    check(changes.nextFor(0) == 3);
    check(changes.nextFor(1) == 2);
    check(changes.nextFor(3) == -1);
    check(changes.nextFor(9) == -1);

    auto first = 0;
    auto last = 0;

    changes.spanOf(0, 16, first, last);
    check(first == 2 && last == 2);

    changes.spanOf(1, 16, first, last);
    check(first == 4 && last == 7);

    changes.spanOf(3, 16, first, last);
    check(first == 12 && last == 15);

    changes.spanOf(4, 16, first, last);
    check(first == 15 && last == 15);

    // A later change at the same sample supersedes it.
    auto same = MakeASound::ParameterChanges {};
    same.add(MakeASound::ParameterChange {.index = 0, .sampleOffset = 3, .value = 0.1f});
    same.add(MakeASound::ParameterChange {.index = 0, .sampleOffset = 3, .value = 0.2f});
    same.spanOf(0, 16, first, last);
    check(last < first);
};

auto parameterStepsCase = test("Core/ParameterChangesForEachStep") = []
{
    struct Step
    {
        int position = 0;
        int offset = 0;
        float value = 0.f;
        bool last = false;
    };

    const auto changes = walkedChanges();
    auto steps = std::vector<Step> {};

    changes.forEachStep(16,
                        2,
                        [&](int position, int offset, float value, bool last)
                        { steps.push_back({position, offset, value, last}); });

    const auto expected = std::vector<Step> {{0, 2, 0.5f, true},
                                             {1, 4, 0.f, false},
                                             {1, 6, 0.25f, false},
                                             {1, 7, 0.375f, true},
                                             {2, 8, 0.2f, true},
                                             {3, 12, 0.5f, false},
                                             {3, 14, 0.6f, false},
                                             {3, 15, 0.65f, true},
                                             {4, 15, 0.3f, true}};

    check(steps.size() == expected.size());

    auto same = steps.size() == expected.size();

    for (auto i = size_t {0}; same && i < steps.size(); ++i)
        same = steps[i].position == expected[i].position
               && steps[i].offset == expected[i].offset
               && near(steps[i].value, expected[i].value)
               && steps[i].last == expected[i].last;

    check(same);
};

auto parameterSegmentsCase = test("Core/ParameterChangesForEachSegment") = []
{
    const auto changes = walkedChanges();
    auto segments = std::vector<std::pair<int, int>> {};

    changes.forEachSegment(
        16, 2, [&](int start, int length) { segments.emplace_back(start, length); });

    const auto expected = std::vector<std::pair<int, int>> {
        {0, 2}, {2, 2}, {4, 2}, {6, 2}, {8, 2}, {10, 2}, {12, 2}, {14, 2}};
    check(segments == expected);

    // Steps alone split only at their offsets.
    auto stepsOnly = MakeASound::ParameterChanges {};
    using MakeASound::ParameterChange;
    stepsOnly.add(ParameterChange {.index = 0, .sampleOffset = 0, .value = 0.1f});
    stepsOnly.add(ParameterChange {.index = 1, .sampleOffset = 5, .value = 0.2f});
    stepsOnly.add(ParameterChange {.index = 0, .sampleOffset = 5, .value = 0.3f});
    segments.clear();
    stepsOnly.forEachSegment(
        16, 2, [&](int start, int length) { segments.emplace_back(start, length); });
    check(segments == (std::vector<std::pair<int, int>> {{0, 5}, {5, 11}}));

    // No changes: the whole block.
    segments.clear();
    MakeASound::ParameterChanges {}.forEachSegment(
        16, 2, [&](int start, int length) { segments.emplace_back(start, length); });
    check(segments == (std::vector<std::pair<int, int>> {{0, 16}}));
};

// Sorted runs interleaved, as one queue per parameter arrives: the merge keeps
// each run's order within an offset, as the insertion sort does.
auto mergeSortCase = test("Core/stableMergeSort") = []
{
    using MakeASound::ParameterChange;

    auto changes = MakeASound::ParameterChanges {};
    auto expected = MakeASound::ParameterChanges {};
    auto scratch = MakeASound::ParameterChanges {};

    for (auto run = 0; run < 7; ++run)
        for (auto offset = 0; offset < 50; offset += 1 + run)
            changes.add(ParameterChange {.index = run, .sampleOffset = offset % 13});

    expected = changes;
    expected.sortByOffset();
    scratch.reserveAtLeast(changes.size());

    MakeASound::Algorithms::stableMergeSort(
        changes,
        scratch,
        [](const ParameterChange& a, const ParameterChange& b)
        { return a.sampleOffset < b.sampleOffset; });

    check(changes.size() == expected.size());

    auto same = true;

    for (auto i = 0; i < changes.size(); ++i)
        same = same && changes[i].index == expected[i].index
               && changes[i].sampleOffset == expected[i].sampleOffset;

    check(same);
};

auto spscPeekCase = test("Core/SPSCQueuePeek") = []
{
    auto queue = MakeASound::SPSCQueue<int, 2> {};
    auto value = -1;

    check(!queue.peek(value) && value == -1);
    check(queue.push(1) && queue.push(2));
    check(queue.peek(value) && value == 1);
    check(queue.peek(value) && value == 1);
    check(queue.pop(value) && value == 1);
    check(queue.peek(value) && value == 2);
    check(queue.push(3));
    check(queue.pop(value) && value == 2);
    check(queue.pop(value) && value == 3);
    check(!queue.peek(value) && value == 3);
};

auto clockReadingsCase = test("Core/Clock/readingsShareSteadyClocksEpoch") = []
{
    static_assert(noexcept(MakeASound::steadyNowUs()));
    static_assert(noexcept(MakeASound::steadyNowMs()));

    const auto before = std::chrono::steady_clock::now().time_since_epoch();
    const auto ms = MakeASound::steadyNowMs();
    const auto us = MakeASound::steadyNowUs();
    const auto later = MakeASound::steadyNowMs();

    check(std::chrono::floor<std::chrono::milliseconds>(before).count() <= ms);
    check(ms <= later);
    check(ms * 1000 <= us && us < (later + 1) * 1000);
};

auto clockElapsedCase =
    test("Core/Clock/millisecondsSinceCountsWholeMilliseconds") = []
{
    const auto now = std::chrono::steady_clock::now();
    static_assert(noexcept(MakeASound::millisecondsSince(now)));

    const auto elapsed =
        MakeASound::millisecondsSince(now - std::chrono::seconds {2});

    check(MakeASound::millisecondsSince(now) >= 0);
    check(elapsed >= 2000 && elapsed < 60000);
    check(MakeASound::millisecondsSince(now + std::chrono::seconds {60}) < 0);
};
} // namespace
