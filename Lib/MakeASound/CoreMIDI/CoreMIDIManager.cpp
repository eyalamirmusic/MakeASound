#include "CoreMIDIManager.h"

#include <eacp/Core/Threads/TaskSemaphore.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Utils/Time.h>

#include <mach/mach_time.h>

#include <algorithm>
#include <utility>

namespace MakeASound::CoreMIDI
{
namespace
{
constexpr auto flagSweepSeconds = 0.1;

constexpr auto clientAttempts = 20;
constexpr auto clientRetryDelay = eacp::Time::MS {100};

template <typename Create>
OSStatus createClient(MIDIClientRef& client, Create&& create)
{
    auto status = create(&client);

    for (auto attempt = 1; status != noErr && attempt < clientAttempts; ++attempt)
    {
        eacp::Time::sleep(clientRetryDelay);

        client = 0;
        status = create(&client);
    }

    if (status != noErr)
        client = 0;

    return status;
}

// Null when the text cannot be encoded.
eacp::CFRef<CFStringRef> createName(const std::string& text) noexcept
{
    return {CFStringCreateWithCString(nullptr, text.c_str(), kCFStringEncodingUTF8)};
}
} // namespace

InputPort::~InputPort()
{
    if (virtualDestination != 0)
        MIDIEndpointDispose(virtualDestination);

    if (sharedInputPort != 0 && source != 0)
        MIDIPortDisconnectSource(sharedInputPort, source);
}

void InputPort::receive(const MIDIPacketList* list)
{
    pipe.loadIgnoredTypes();

    auto onPacket = [this](Span<const std::uint8_t> bytes, MidiTimePoint timestamp)
    { pipe.parse(bytes, timestamp); };

    forEachPacket(list, onPacket);
}

NotifyLoop& NotifyLoop::get()
{
    return eacp::Singleton::getImmortal<NotifyLoop>();
}

NotifyLoop::NotifyLoop()
{
    auto ready = eacp::Threads::TaskSemaphore {};
    auto* signal = &ready;

    eacp::Threads::launch(
        [this, signal]
        {
            loop.store(CFRunLoopGetCurrent());

            auto context = CFRunLoopSourceContext {};
            context.perform = [](void*) {};

            auto* idle = CFRunLoopSourceCreate(nullptr, 0, &context);
            CFRunLoopAddSource(CFRunLoopGetCurrent(), idle, kCFRunLoopDefaultMode);

            createClient(keepAlive,
                         [](MIDIClientRef* out)
                         {
                             return MIDIClientCreate(CFSTR("MakeASound Keep-Alive"),
                                                     nullptr,
                                                     nullptr,
                                                     out);
                         });

            signal->signal();

            while (true)
                CFRunLoopRun();
        },
        {.name = "Core MIDI Notify", .joinAtShutdown = false});

    ready.wait();
}

void NotifyLoop::call(const std::function<void()>& work)
{
    auto* target = loop.load();

    if (target == nullptr || CFRunLoopGetCurrent() == target)
    {
        work();
        return;
    }

    auto done = eacp::Threads::TaskSemaphore {};

    auto* task = &work;
    auto* signal = &done;

    CFRunLoopPerformBlock(target, kCFRunLoopDefaultMode, ^{
      (*task)();
      signal->signal();
    });

    CFRunLoopWakeUp(target);
    done.wait();
}

MidiManager::MidiManager()
    : gate(std::make_shared<NotifyGate>())
{
    gate->owner = this;
    NotifyLoop::get().call([this] { start(); });
}

MidiManager::~MidiManager()
{
    {
        auto lock = eacp::Threads::ScopedLock(gate->mutex);
        gate->owner = nullptr;
    }

    closeAllInputs();
    closeOutput();

    NotifyLoop::get().call([this] { stop(); });
}

void MidiManager::start()
{
    auto gateForBlock = gate;

    auto notify = ^(const MIDINotification* message) {
      auto lock = eacp::Threads::ScopedLock(gateForBlock->mutex);

      if (gateForBlock->owner != nullptr)
          gateForBlock->owner->handleNotification(message);
    };

    auto status = createClient(
        client,
        [notify](MIDIClientRef* out)
        { return MIDIClientCreateWithBlock(CFSTR("MakeASound"), out, notify); });

    if (status == noErr)
        status = MIDIInputPortCreateWithBlock(
            client,
            CFSTR("MakeASound Input"),
            &inputPort,
            ^(const MIDIPacketList* list, void* refCon) {
              if (refCon != nullptr)
                  static_cast<InputPort*>(refCon)->receive(list);
            });

    if (status == noErr)
        status =
            MIDIOutputPortCreate(client, CFSTR("MakeASound Output"), &outputPort);

    record(status);

    if (status != noErr)
        return;

    auto context = CFRunLoopTimerContext {0, this, nullptr, nullptr, nullptr};

    sweepTimer.reset(CFRunLoopTimerCreate(
        nullptr,
        CFAbsoluteTimeGetCurrent() + flagSweepSeconds,
        flagSweepSeconds,
        0,
        0,
        [](CFRunLoopTimerRef, void* info)
        { static_cast<MidiManager*>(info)->publishInputFlags(); },
        &context));

    CFRunLoopAddTimer(CFRunLoopGetCurrent(), sweepTimer, kCFRunLoopDefaultMode);
}

void MidiManager::stop()
{
    if (sweepTimer)
    {
        CFRunLoopRemoveTimer(
            CFRunLoopGetCurrent(), sweepTimer, kCFRunLoopDefaultMode);
        sweepTimer.release();
    }

    if (inputPort != 0)
        MIDIPortDispose(inputPort);

    if (outputPort != 0)
        MIDIPortDispose(outputPort);

    if (client != 0)
        MIDIClientDispose(client);

    inputPort = 0;
    outputPort = 0;
    client = 0;
}

void MidiManager::handleNotification(const MIDINotification* message)
{
    if (message == nullptr)
        return;

    auto added = message->messageID == kMIDIMsgObjectAdded;

    if (!added && message->messageID != kMIDIMsgObjectRemoved)
        return;

    const auto& change =
        *reinterpret_cast<const MIDIObjectAddRemoveNotification*>(message);

    if (change.childType != kMIDIObjectType_Source
        && change.childType != kMIDIObjectType_Destination)
        return;

    notifyHost(added ? MidiNotification::PortAdded : MidiNotification::PortRemoved);
}

Error MidiManager::record(OSStatus status)
{
    return record(getError(status));
}

bool MidiManager::isAvailable() const
{
    return client != 0;
}

Vector<MidiPortInfo> MidiManager::getInputPorts()
{
    if (client == 0)
        return {};

    return getPorts(Direction::Input, inputRegistry);
}

Vector<MidiPortInfo> MidiManager::getOutputPorts()
{
    if (client == 0)
        return {};

    return getPorts(Direction::Output, outputRegistry);
}

int MidiManager::resolveInput(int portId)
{
    getInputPorts();
    return inputRegistry.portNumberForId(portId);
}

int MidiManager::resolveOutput(int portId)
{
    getOutputPorts();
    return outputRegistry.portNumberForId(portId);
}

InputPort* MidiManager::createInput(int portId, const MidiInputCallback& cb)
{
    return addInput(makeInput(portId, cb));
}

Error MidiManager::openInput(int portId, const MidiInputCallback& cb)
{
    auto isVirtualPortId = portId < 0;

    if (isVirtualPortId)
        return record(Error::INVALID_PARAMETER);

    closeInput(portId);

    if (client == 0 || inputPort == 0)
        return record(Error::SYSTEM_ERROR);

    auto endpoint = getEndpoint(Direction::Input, resolveInput(portId));

    if (endpoint == 0)
        return record(Error::INVALID_PARAMETER);

    auto* port = createInput(portId, cb);
    auto status = MIDIPortConnectSource(inputPort, endpoint, port);

    if (status != noErr)
    {
        closeInput(portId);
        return record(status);
    }

    port->source = endpoint;
    port->sharedInputPort = inputPort;

    return record(noErr);
}

std::optional<int> MidiManager::openVirtualInput(const std::string& name,
                                                 const MidiInputCallback& cb)
{
    if (client == 0)
    {
        record(Error::SYSTEM_ERROR);
        return std::nullopt;
    }

    auto cfName = createName(name);

    if (!cfName)
    {
        record(Error::INVALID_PARAMETER);
        return std::nullopt;
    }

    auto portId = nextVirtualPortId--;
    auto* port = createInput(portId, cb);

    auto endpoint = MIDIEndpointRef {};
    auto status = MIDIDestinationCreateWithBlock(
        client, cfName, &endpoint, ^(const MIDIPacketList* list, void*) {
          port->receive(list);
        });

    if (status != noErr)
    {
        closeInput(portId);
        record(status);
        return std::nullopt;
    }

    port->virtualDestination = endpoint;
    record(noErr);

    return portId;
}

Error MidiManager::openOutput(int portId)
{
    closeOutput();

    if (client == 0 || outputPort == 0)
        return record(Error::SYSTEM_ERROR);

    auto endpoint = getEndpoint(Direction::Output, resolveOutput(portId));

    if (endpoint == 0)
        return record(Error::INVALID_PARAMETER);

    destination = endpoint;

    return record(noErr);
}

Error MidiManager::openVirtualOutput(const std::string& name)
{
    closeOutput();

    if (client == 0)
        return record(Error::SYSTEM_ERROR);

    auto cfName = createName(name);

    if (!cfName)
        return record(Error::INVALID_PARAMETER);

    auto status = MIDISourceCreate(client, cfName, &virtualSource);

    if (status != noErr)
    {
        virtualSource = 0;
        return record(status);
    }

    return record(noErr);
}

void MidiManager::closeOutput()
{
    if (virtualSource != 0)
    {
        MIDIEndpointDispose(virtualSource);
        virtualSource = 0;
    }

    destination = 0;
}

bool MidiManager::isOutputOpen() const
{
    return destination != 0 || virtualSource != 0;
}

Error MidiManager::sendMessage(const std::uint8_t* bytes, std::size_t size)
{
    if (!isOutputOpen())
        return record(Error::INVALID_USE);

    if (bytes == nullptr || size == 0)
        return record(Error::INVALID_PARAMETER);

    auto total = static_cast<int>(size);
    auto sent = 0;
    auto buffer = PacketListBuffer {};

    auto timestamp = static_cast<MIDITimeStamp>(mach_absolute_time());

    while (sent < total)
    {
        auto taken = buildPacketList(buffer, bytes + sent, total - sent, timestamp);

        if (taken <= 0)
            return record(Error::MEMORY_ERROR);

        auto status = virtualSource != 0
                          ? MIDIReceived(virtualSource, buffer.get())
                          : MIDISend(outputPort, destination, buffer.get());

        if (status != noErr)
            return record(status);

        sent += taken;
    }

    return record(noErr);
}

} // namespace MakeASound::CoreMIDI
