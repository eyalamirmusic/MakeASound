#include "CoreMIDIManager.h"

namespace MakeASound
{

OwningPointer<MidiBackend> makeMidiBackend()
{
    return EA::makeOwned<CoreMIDI::MidiManager>();
}

} // namespace MakeASound
