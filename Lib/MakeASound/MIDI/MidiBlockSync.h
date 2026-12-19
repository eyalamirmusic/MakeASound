#pragma once

#include "MidiInfo.h"

namespace MakeASound
{

class MidiManager;

// For queue-mode inputs. Events land one block late, at their arrival's offset.
class MidiBlockSync
{
public:
    // Audio thread, once per callback.
    void drainForBlock(MidiManager& midi, int numSamples, int sampleRate);

    // After a stream restart, xrun or config change.
    void reset() noexcept;

    const MidiEvents& events() const noexcept { return buffer; }
    bool empty() const noexcept { return buffer.empty(); }

private:
    MidiEvents buffer;
    MidiTimePoint prevBlockStart {};
    bool hasPrevBlock {false};
};

} // namespace MakeASound
