#pragma once

#include "../DSP/SincResampler.h"
#include "../Files/AudioFileLoading.h"

#include <cstdint>
#include <memory>

namespace MakeASound::Convolution
{

struct ImpulseResponseOptions
{
    // Anything longer is cut there, with a short fade-out.
    double maxSeconds = 30.0;

    // One gain for all channels, giving the loudest one unit energy once at 48 kHz.
    bool normaliseEnergy = true;

    DSP::SincQuality quality;
};

struct ImpulseResponseInfo
{
    // Of the whole file, before any cut.
    int numChannels = 0;
    std::int64_t numSamples = 0;
    double sampleRate = 0.0;

    // How many of numSamples are played.
    int numSamplesUsed = 0;

    double getSecondsUsed() const noexcept { return numSamplesUsed / sampleRate; }
};

// An immutable response at its own rate, ready to be resampled to any other. Holds
// the first two channels only.
class ImpulseResponse
{
public:
    // Allocates. Null for a response without samples, with a sample that is not
    // finite, or with a rate outside 1 kHz to 1.6 MHz.
    static std::shared_ptr<const ImpulseResponse>
        create(const Files::LoadedAudio& audio,
               const ImpulseResponseOptions& options = {});

    const ImpulseResponseInfo& getInfo() const noexcept { return info; }

    // Allocates. Scaled so that convolving with it has the same gain at any rate.
    Buffer resampledTo(double sampleRate) const;

private:
    ImpulseResponse(Buffer samplesToUse,
                    const ImpulseResponseInfo& infoToUse,
                    const DSP::SincQuality& qualityToUse) noexcept;

    Buffer samples;
    ImpulseResponseInfo info;
    DSP::SincQuality quality;
};

} // namespace MakeASound::Convolution
