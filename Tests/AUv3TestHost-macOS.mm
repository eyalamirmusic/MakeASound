#include "AUv3TestHostPlatform.h"

AudioComponentInstantiationOptions AUv3Host::inProcessOption() noexcept
{
    return kAudioComponentInstantiation_LoadInProcess;
}
