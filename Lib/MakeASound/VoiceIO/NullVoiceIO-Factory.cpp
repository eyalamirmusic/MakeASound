#include "../Devices/VoiceProcessing.h"
#include "../Devices/VoiceProcessingBackend.h"

namespace MakeASound
{

// No voice processing off Apple. DeviceManager refuses a config that asks for it
// with Error::NOT_SUPPORTED before reaching here, so this is only a backstop.
OwningPointer<VoiceProcessingBackend> makeVoiceProcessingBackend()
{
    return {};
}

bool isVoiceProcessingAvailable()
{
    return false;
}

} // namespace MakeASound
