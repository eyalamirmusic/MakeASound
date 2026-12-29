#include "NullMidiManager.h"

namespace MakeASound
{

OwningPointer<MidiBackend> makeMidiBackend()
{
    return EA::makeOwned<NullMIDI::MidiManager>();
}

} // namespace MakeASound
