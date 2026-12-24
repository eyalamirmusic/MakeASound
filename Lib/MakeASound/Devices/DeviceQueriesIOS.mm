#include "DeviceQueries.h"
#include "../Audio/ProcessContext.h"

#import <AVFoundation/AVFoundation.h>

namespace MakeASound
{
namespace
{
// A menu, not a guarantee: iOS grants the nearest rate the route supports.
Vector<int> askableSampleRates(int current)
{
    auto rates = Vector<int> {8000, 11025, 16000, 22050, 32000, 44100, 48000};

    if (current > 0)
        rates.addIfNotThere(current);

    rates.sort();

    return rates;
}
} // namespace

Vector<int> getSupportedBlockSizes(const DeviceInfo& /*device*/)
{
    auto sizes = Vector<int>();

    for (auto size = 64; size <= 2048; size *= 2)
        sizes.add(size);

    return sizes;
}

int getRouteLatency(const DeviceInfo& /*device*/, bool input)
{
    @autoreleasepool
    {
        auto* session = [AVAudioSession sharedInstance];
        auto seconds = input ? session.inputLatency : session.outputLatency;

        return static_cast<int>(seconds * session.sampleRate);
    }
}

std::string getDefaultDeviceName(bool /*input*/)
{
    return {};
}

int getCurrentSampleRate(const DeviceInfo& /*device*/)
{
    @autoreleasepool
    {
        return roundSampleRate([AVAudioSession sharedInstance].sampleRate);
    }
}

int getCurrentSampleRate(const EndpointId& /*endpoint*/)
{
    return getCurrentSampleRate(DeviceInfo {});
}

std::optional<NativeFormat> getNativeFormat(bool input)
{
    @autoreleasepool
    {
        auto* session = [AVAudioSession sharedInstance];

        auto format = NativeFormat {};
        format.sampleRate = roundSampleRate(session.sampleRate);
        format.sampleRates = askableSampleRates(format.sampleRate);

        format.channels = static_cast<int>(
            input ? session.maximumInputNumberOfChannels
                  : session.maximumOutputNumberOfChannels);

        if (format.channels == 0)
            format.channels =
                static_cast<int>(input ? session.inputNumberOfChannels
                                       : session.outputNumberOfChannels);

        return format;
    }
}

} // namespace MakeASound
