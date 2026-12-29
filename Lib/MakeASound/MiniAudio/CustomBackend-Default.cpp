#include "CustomBackend.h"

namespace MakeASound::MiniAudio
{

Backend getCustomBackend()
{
    return Backend::Unknown;
}

void setCustomBackend(ma_context_config&)
{
}

bool customBackendCallsBackPerPeriod()
{
    return false;
}

} // namespace MakeASound::MiniAudio
