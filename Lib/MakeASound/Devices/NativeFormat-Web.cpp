#include "DeviceQueries.h"

#include <emscripten/em_js.h>

// What miniaudio's own device query does, once per process rather than once
// per device per enumeration: a settings panel enumerates twice a second, and
// every AudioContext the query made was a new one. 0 where there is none.
EM_JS(int, makeasound_web_sample_rate, (), {
    try {
        var Context = globalThis.AudioContext || globalThis.webkitAudioContext;
        var temporary = new Context();
        var rate = temporary.sampleRate;
        temporary.close();
        return rate;
    } catch (error) {
        return 0;
    }
});

namespace MakeASound
{

// Web Audio mixes any channel count to and from the device, which counts as
// stereo, as miniaudio's own answer of "any" does (collectChannelCount).
std::optional<NativeFormat> getNativeFormat(bool /*input*/)
{
    static const auto sampleRate = makeasound_web_sample_rate();

    if (sampleRate <= 0)
        return std::nullopt;

    return NativeFormat {2, sampleRate, {}};
}

} // namespace MakeASound
