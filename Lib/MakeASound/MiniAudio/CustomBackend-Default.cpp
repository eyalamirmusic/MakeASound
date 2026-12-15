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

} // namespace MakeASound::MiniAudio
