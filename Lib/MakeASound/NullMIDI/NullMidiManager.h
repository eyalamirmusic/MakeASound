#pragma once

#include "../MIDI/MidiBackend.h"

#include <atomic>
#include <optional>

namespace MakeASound::NullMIDI
{

// No MIDI: every list is empty and every open fails with SYSTEM_ERROR.
struct MidiManager : MidiBackend
{
    bool isAvailable() const override;
    Error getLastError() const override;

    Vector<MidiPortInfo> getInputPorts() override;
    Vector<MidiPortInfo> getOutputPorts() override;

    Error openInput(int portId, const MidiInputCallback& cb) override;
    std::optional<int> openVirtualInput(const std::string& name,
                                        const MidiInputCallback& cb) override;

    void closeInput(int portId) override;
    void closeAllInputs() override;
    bool isInputOpen(int portId) const override;
    Vector<int> getOpenInputPorts() const override;
    void drainMessages(Vector<MidiInputEvent>& out) override;

    Error openOutput(int portId) override;
    Error openVirtualOutput(const std::string& name) override;
    void closeOutput() override;
    bool isOutputOpen() const override;

    Error sendMessage(const std::uint8_t* bytes, std::size_t size) override;

private:
    Error record(Error error) noexcept;

    std::atomic<Error> lastError {Error::NoError};
};

} // namespace MakeASound::NullMIDI
