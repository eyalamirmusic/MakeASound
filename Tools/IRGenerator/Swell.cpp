#include "Swell.h"

#include "Filters.h"
#include "NoiseTail.h"

#include <utility>

namespace IRGenerator
{

Response makeReverseSwell()
{
    constexpr auto seed = 6u;
    constexpr auto seconds = 1.5;
    constexpr auto peakTime = 1.38;
    constexpr auto riseTimes = DecayTimes {1.9, 1.1};
    constexpr auto releaseSeconds = 0.2;
    constexpr auto fadeSeconds = 0.06;
    constexpr auto lowestFrequency = 120.0;
    constexpr auto highestFrequency = 9000.0;

    auto envelope = [](double time, double riseSeconds)
    {
        return time < peakTime ? getDecayGain(peakTime - time, riseSeconds)
                               : getDecayGain(time - peakTime, releaseSeconds);
    };

    auto random = Random {seed};
    auto response = Response {};

    for (auto channel = 0; channel < 2; ++channel)
    {
        auto samples = makeShapedNoise(seconds, riseTimes, random, envelope);
        applyFilter(samples, makeLowPass(highestFrequency));
        applyFilter(samples, makeHighPass(lowestFrequency));
        response.push_back(std::move(samples));
    }

    finish(response, fadeSeconds);
    return response;
}

} // namespace IRGenerator
