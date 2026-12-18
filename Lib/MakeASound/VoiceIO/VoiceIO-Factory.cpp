#include "VoiceIODeviceManager.h"
#include "../Devices/VoiceProcessing.h"

namespace MakeASound
{

OwningPointer<VoiceProcessingBackend> makeVoiceProcessingBackend()
{
    return EA::makeOwned<VoiceIO::DeviceManager>();
}

bool isVoiceProcessingAvailable()
{
    return true;
}

} // namespace MakeASound
