#include "WinMidiManager.h"

namespace MakeASound
{

OwningPointer<MidiBackend> makeMidiBackend()
{
    return EA::makeOwned<WinMIDI::MidiManager>();
}

} // namespace MakeASound
