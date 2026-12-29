#include "DeviceQueries.h"

// Devices-Web.js: a temporary AudioContext's rate, 0 where there is none.
extern "C" int makeasound_web_sample_rate();

namespace MakeASound
{

std::optional<NativeFormat> getNativeFormat(bool /*input*/)
{
    static const auto sampleRate = makeasound_web_sample_rate();

    if (sampleRate <= 0)
        return std::nullopt;

    return NativeFormat {2, sampleRate, {}};
}

} // namespace MakeASound
