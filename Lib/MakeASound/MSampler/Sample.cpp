#include "Sample.h"

namespace MakeASound::MSampler
{

Sample::Sample(Key, Buffer audioToUse, double sampleRateToUse)
    : audio(audioToUse.isOwning() ? std::move(audioToUse) : Buffer::copyOf(audioToUse))
    , sampleRate(sampleRateToUse)
{
}

double Sample::getLengthSeconds() const noexcept
{
    if (sampleRate <= 0.0)
        return 0.0;

    return static_cast<double>(getNumFrames()) / sampleRate;
}

SamplePtr makeSample(Buffer audio, double sampleRate)
{
    if (audio.isEmpty() || sampleRate <= 0.0)
        return nullptr;

    return makeMessageThreadPtr<Sample>(Sample::Key(), std::move(audio), sampleRate);
}

} // namespace MakeASound::MSampler
