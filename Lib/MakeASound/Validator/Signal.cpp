#include "Signal.h"

#include <cmath>

namespace MakeASound::Validator
{

namespace
{
template <typename Predicate>
int countSamples(const Buffer& buffer, Predicate matches) noexcept
{
    auto count = 0;

    for (auto channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        const auto* samples = buffer.getChannelPointer(channel);

        for (auto i = 0; i < buffer.getNumSamples(); ++i)
            if (matches(samples[i]))
                ++count;
    }

    return count;
}
} // namespace

int countNaNs(const Buffer& buffer) noexcept
{
    return countSamples(buffer, [](float sample) { return std::isnan(sample); });
}

int countInfs(const Buffer& buffer) noexcept
{
    return countSamples(buffer, [](float sample) { return std::isinf(sample); });
}

int countSubnormals(const Buffer& buffer) noexcept
{
    return countSamples(buffer,
                        [](float sample)
                        { return std::fpclassify(sample) == FP_SUBNORMAL; });
}

void fillNoise(Buffer& buffer, Random& random) noexcept
{
    for (auto channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        auto* samples = buffer.getChannelPointer(channel);

        for (auto i = 0; i < buffer.getNumSamples(); ++i)
            samples[i] = random.nextBipolar();
    }
}

} // namespace MakeASound::Validator
