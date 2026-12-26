#include "SpeakerCabinet.h"

#include "Filters.h"

#include <utility>

namespace IRGenerator
{

Response makeSpeakerCabinet()
{
    struct Bounce
    {
        double seconds;
        double gain;
    };

    constexpr auto seconds = 0.05;
    constexpr auto fadeSeconds = 0.015;

    auto samples = makeSilence(seconds);

    for (auto [time, gain]: {Bounce {0.0, 1.0},
                             Bounce {0.0004, -0.35},
                             Bounce {0.0011, 0.2},
                             Bounce {0.0027, -0.12}})
        samples[static_cast<std::size_t>(toSampleCount(time))] = gain;

    for (auto& filter: {makeHighPass(75.0, 1.1),
                        makePeak(120.0, 1.8, 6.0),
                        makePeak(420.0, 1.0, -5.0),
                        makePeak(1300.0, 2.5, 3.0),
                        makePeak(2600.0, 2.0, 7.0),
                        makeLowPass(4800.0, 0.9),
                        makeLowPass(5500.0)})
        applyFilter(samples, filter);

    auto response = Response {std::move(samples)};
    finish(response, fadeSeconds);
    return response;
}

} // namespace IRGenerator
