#include "../Devices/VoiceProcessing.h"
#include "../Devices/VoiceProcessingBackend.h"

namespace MakeASound
{

OwningPointer<VoiceProcessingBackend> makeVoiceProcessingBackend()
{
    return {};
}

bool isVoiceProcessingAvailable()
{
    return false;
}

} // namespace MakeASound
