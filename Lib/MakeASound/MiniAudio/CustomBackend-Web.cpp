#include "CustomBackend.h"

// Weak: MakeASoundWebAudioWorklet's AudioWorklet backend replaces it.
namespace MakeASound::MiniAudio
{

__attribute__((weak)) Backend getCustomBackend()
{
    return Backend::Unknown;
}

__attribute__((weak)) void setCustomBackend(ma_context_config&)
{
}

__attribute__((weak)) bool customBackendCallsBackPerPeriod()
{
    return false;
}

} // namespace MakeASound::MiniAudio
