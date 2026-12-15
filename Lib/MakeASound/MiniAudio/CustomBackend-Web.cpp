#include "CustomBackend.h"

// No custom backend, weak so that a THREADS executable's AudioWorklet one
// (CustomBackend-WebAudioWorklet.cpp, MakeASoundWebAudioWorklet) replaces it.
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
