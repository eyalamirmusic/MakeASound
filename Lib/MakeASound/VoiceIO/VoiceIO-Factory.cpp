#include "VoiceIODeviceManager.h"
#include "../Devices/VoiceProcessing.h"

namespace MakeASound
{

// The one TU that names the voice-processing backend on Apple; Lib/Devices.cmake
// builds this file or NullVoiceIO-Factory.cpp, never both.
OwningPointer<VoiceProcessingBackend> makeVoiceProcessingBackend()
{
    return EA::makeOwned<VoiceIO::DeviceManager>();
}

bool isVoiceProcessingAvailable()
{
    return true;
}

} // namespace MakeASound
