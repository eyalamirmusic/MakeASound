#include "ImpulseResponse.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace MakeASound::Convolution
{
namespace
{
constexpr auto mostUsedChannels = 2;
constexpr auto lowestRate = 1.0e3;
constexpr auto highestRate = 1.6e6;
constexpr auto cutFadeSeconds = 0.02;
constexpr auto silentEnergy = 1.0e-20;
constexpr auto energyReferenceRate = 48000.0;

int countUsedSamples(const Files::LoadedAudio& audio, double maxSeconds) noexcept
{
    auto most = std::max(1.0, std::ceil(maxSeconds * audio.sampleRate));
    auto available = audio.audio.getNumSamples();
    return static_cast<int>(std::min(most, static_cast<double>(available)));
}

void fadeOutEnd(Buffer& samples, double sampleRate) noexcept
{
    auto numSamples = samples.getNumSamples();
    auto wanted = static_cast<int>(std::ceil(cutFadeSeconds * sampleRate));
    auto length = std::min(wanted, numSamples);

    for (auto channel: samples)
        for (auto remaining = 1; remaining <= length; ++remaining)
            channel[numSamples - remaining] *=
                static_cast<float>(remaining) / static_cast<float>(length + 1);
}

double getLoudestEnergy(const Buffer& samples) noexcept
{
    auto loudest = 0.0;

    for (auto channel: samples)
    {
        auto energy = 0.0;

        for (auto sample: channel)
            energy += static_cast<double>(sample) * sample;

        if (!std::isfinite(energy))
            return energy;

        loudest = std::max(loudest, energy);
    }

    return loudest;
}
} // namespace

ImpulseResponse::ImpulseResponse(Buffer samplesToUse,
                                 const ImpulseResponseInfo& infoToUse,
                                 const DSP::SincQuality& qualityToUse) noexcept
    : samples(std::move(samplesToUse))
    , info(infoToUse)
    , quality(qualityToUse)
{
}

std::shared_ptr<const ImpulseResponse>
    ImpulseResponse::create(const Files::LoadedAudio& audio,
                            const ImpulseResponseOptions& options)
{
    auto hasUsableRate =
        audio.sampleRate >= lowestRate && audio.sampleRate <= highestRate;

    if (audio.audio.isEmpty() || !hasUsableRate)
        return nullptr;

    auto numSamplesHeld = std::int64_t {audio.audio.getNumSamples()};
    auto info = ImpulseResponseInfo {audio.audio.getNumChannels(),
                                     std::max(numSamplesHeld, audio.numFramesInFile),
                                     audio.sampleRate,
                                     countUsedSamples(audio, options.maxSeconds)};

    auto samples =
        Buffer {std::min(info.numChannels, mostUsedChannels), info.numSamplesUsed};
    samples.copyFrom(audio.audio);

    if (info.numSamplesUsed < info.numSamples)
        fadeOutEnd(samples, info.sampleRate);

    auto energy = getLoudestEnergy(samples) * info.sampleRate / energyReferenceRate;

    if (!std::isfinite(energy))
        return nullptr;

    if (options.normaliseEnergy && energy > silentEnergy)
        samples.applyGain(static_cast<float>(1.0 / std::sqrt(energy)));

    return std::shared_ptr<const ImpulseResponse>(
        new ImpulseResponse {std::move(samples), info, options.quality});
}

Buffer ImpulseResponse::resampledTo(double sampleRate) const
{
    auto result = DSP::resample(samples, info.sampleRate, sampleRate, quality);

    if (sampleRate != info.sampleRate)
        result.applyGain(static_cast<float>(info.sampleRate / sampleRate));

    return result;
}

} // namespace MakeASound::Convolution
