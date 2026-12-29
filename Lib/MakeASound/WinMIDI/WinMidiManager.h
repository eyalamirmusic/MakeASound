#pragma once

#include "WinMIDI-Backend.h"
#include "../MIDI/MidiBackendWithInputs.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace MakeASound::WinMIDI
{

// One slot of an input's SysEx ring; a longer dump spills into the next slot.
struct SysExBuffer
{
    static constexpr auto bytes = 1024;

    MIDIHDR header {};
    std::array<char, bytes> storage {};
    bool prepared {false};
};

struct InputPort
{
    static constexpr auto numSysExBuffers = 4;

    ~InputPort();

    // Opens and starts the device. Open `pipe` first.
    Error open(int deviceNumber);

    // WinMM's callback thread.
    void handleShortMessage(DWORD_PTR packed, DWORD_PTR timestamp);
    void handleLongMessage(MIDIHDR* midiHeader, DWORD_PTR timestamp, bool failed);

    MidiInputPipe pipe;

    HMIDIIN handle {};

    // steady_clock as of midiInStart.
    MidiTimePoint startTime {};

private:
    // True once every prepared header is back from the driver.
    bool unprepareBuffers();
    void close();

    std::array<SysExBuffer, numSysExBuffers> buffers {};

    std::atomic<bool> closing {false};
    bool running {false};
};

// No virtual ports. PortAdded/PortRemoved are raised only when a host enumerates.
struct MidiManager : MidiBackendWithInputs<InputPort>
{
    MidiManager();
    ~MidiManager() override;

    bool isAvailable() const override;

    Vector<MidiPortInfo> getInputPorts() override;
    Vector<MidiPortInfo> getOutputPorts() override;

    Error openInput(int portId, const MidiInputCallback& cb) override;
    std::optional<int> openVirtualInput(const std::string& name,
                                        const MidiInputCallback& cb) override;

    Error openOutput(int portId) override;
    Error openVirtualOutput(const std::string& name) override;
    void closeOutput() override;
    bool isOutputOpen() const override;

    Error sendMessage(const std::uint8_t* bytes, std::size_t size) override;

private:
    // Enumerates and publishes every pending notification, on the host's thread.
    Vector<MidiPortInfo> scan(Direction direction);
    void publishPortChanges(Vector<int>& known, const Vector<MidiPortInfo>& ports);

    int resolveInput(int portId);
    int resolveOutput(int portId);

    Error sendSysEx(const std::uint8_t* bytes, int size);

    using MidiBackendWithInputs::record;
    Error record(MMRESULT result);

    HMIDIOUT output {};

    // Sized once at open: the outgoing SysEx limit.
    std::vector<char> sysExOut;

    MidiPortRegistry inputRegistry;
    MidiPortRegistry outputRegistry;

    // As of the last scan.
    Vector<int> knownInputs;
    Vector<int> knownOutputs;
};

} // namespace MakeASound::WinMIDI
