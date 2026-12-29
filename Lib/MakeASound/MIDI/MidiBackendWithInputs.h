#pragma once

#include "../Realtime/SpinLock.h"
#include "MidiBackend.h"
#include "MidiInputPipe.h"

#include <atomic>
#include <chrono>
#include <utility>

namespace MakeASound
{

// The open-input list shared by every backend. `Port` has a MidiInputPipe `pipe`.
template <class Port>
class MidiBackendWithInputs : public MidiBackend
{
public:
    MidiBackendWithInputs()
        : epoch(std::chrono::steady_clock::now())
    {
    }

    Error getLastError() const override
    {
        return lastError.load(std::memory_order_relaxed);
    }

    void closeInput(int portId) override { removeInput(portId); }
    void closeAllInputs() override { removeAllInputs(); }

    bool isInputOpen(int portId) const override
    {
        for (auto& p: inputs)
            if (p->pipe.getPortId() == portId)
                return true;

        return false;
    }

    Vector<int> getOpenInputPorts() const override
    {
        auto result = Vector<int> {};
        result.reserve(inputs.size());

        for (auto& p: inputs)
            result.add(p->pipe.getPortId());

        return result;
    }

    void drainMessages(Vector<MidiInputEvent>& out) override
    {
        auto lock = ScopedTryLock(inputsLock);

        if (!lock.held)
            return;

        for (auto& port: inputs)
            port->pipe.drainInto(out);
    }

    void setIgnoredTypes(bool clock, bool activeSense) override
    {
        MidiBackend::setIgnoredTypes(clock, activeSense);
        inputFlags.setIgnoredTypes(clock, activeSense);
    }

protected:
    // Not yet in the list; pass it to addInput().
    OwningPointer<Port> makeInput(int portId, const MidiInputCallback& cb)
    {
        auto port = EA::makeOwned<Port>();
        port->pipe.open(portId, cb, getMaxSysExBytes(), epoch, inputFlags);

        return port;
    }

    Port* addInput(OwningPointer<Port> port)
    {
        auto* added = port.get();

        auto lock = ScopedSpinLock(inputsLock);
        inputs.add(std::move(port));

        return added;
    }

    void removeInput(int portId)
    {
        auto lock = ScopedSpinLock(inputsLock);
        inputs.eraseIf([portId](auto& p) { return p->pipe.getPortId() == portId; });
    }

    void removeAllInputs()
    {
        auto lock = ScopedSpinLock(inputsLock);
        inputs.clear();
    }

    // Never on the audio thread: it notifies.
    void publishInputFlags()
    {
        if (inputFlags.overflowed.exchange(false))
            notifyHost(MidiNotification::QueueOverflow);

        if (inputFlags.droppedSysEx.exchange(false))
            notifyHost(MidiNotification::SysExDropped);
    }

    Error record(Error error) noexcept
    {
        lastError.store(error, std::memory_order_relaxed);
        return error;
    }

    EA::OwnedVector<Port> inputs;
    EA::Locks::PrimitiveSpinLock inputsLock;

    MidiInputFlags inputFlags;

    // MidiMessage::timestamp is in seconds from here.
    MidiTimePoint epoch;

private:
    std::atomic<Error> lastError {Error::NoError};
};

} // namespace MakeASound
