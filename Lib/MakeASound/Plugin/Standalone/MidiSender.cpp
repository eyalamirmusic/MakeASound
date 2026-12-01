#include "MidiSender.h"

#include <eacp/Core/Utils/Time.h>

namespace MakeASound::Standalone
{

MidiSender::MidiSender(MidiManager& midiToUse)
    : midi(midiToUse)
{
}

MidiSender::~MidiSender()
{
    stop();
}

bool MidiSender::push(const MIDI::Event& event) noexcept
{
    return queue.push(event);
}

void MidiSender::start()
{
    if (thread.isJoinable())
        return;

    // What queued up while stopped was meant for a port that is gone.
    auto stale = MIDI::Event {};

    while (queue.pop(stale))
    {
    }

    running = true;
    thread.start([this] { run(); });
}

void MidiSender::stop()
{
    if (!thread.isJoinable())
        return;

    running = false;
    thread.join();
}

void MidiSender::run()
{
    auto event = MIDI::Event {};

    while (running)
    {
        while (queue.pop(event))
            if (midi.isOutputOpen())
                midi.sendMessage(event);

        eacp::Time::sleepMS(1);
    }
}

} // namespace MakeASound::Standalone
