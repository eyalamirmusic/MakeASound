#include "ALSAMidiManager.h"

namespace MakeASound
{

OwningPointer<MidiBackend> makeMidiBackend()
{
    return EA::makeOwned<ALSA::MidiManager>();
}

} // namespace MakeASound
