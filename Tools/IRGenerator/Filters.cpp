#include "Filters.h"

#include <cmath>

namespace IRGenerator
{
namespace
{
struct Angle
{
    Angle(double frequency, double q)
        : cosine(std::cos(getRadians(frequency)))
        , alpha(std::sin(getRadians(frequency)) / (2.0 * q))
    {
    }

    static double getRadians(double frequency)
    {
        return 2.0 * std::numbers::pi * frequency / sampleRate;
    }

    double cosine;
    double alpha;
};
} // namespace

FilterCoefficients makeLowPass(double frequency, double q)
{
    auto [cosine, alpha] = Angle {frequency, q};
    auto scale = 1.0 / (1.0 + alpha);
    auto b1 = (1.0 - cosine) * scale;

    return {b1 / 2.0, b1, b1 / 2.0, -2.0 * cosine * scale, (1.0 - alpha) * scale};
}

FilterCoefficients makeHighPass(double frequency, double q)
{
    auto [cosine, alpha] = Angle {frequency, q};
    auto scale = 1.0 / (1.0 + alpha);
    auto b1 = -(1.0 + cosine) * scale;

    return {-b1 / 2.0, b1, -b1 / 2.0, -2.0 * cosine * scale, (1.0 - alpha) * scale};
}

FilterCoefficients makePeak(double frequency, double q, double decibels)
{
    auto [cosine, alpha] = Angle {frequency, q};
    auto amplitude = std::sqrt(decibelsToGain(decibels));
    auto boost = alpha * amplitude;
    auto cut = alpha / amplitude;
    auto scale = 1.0 / (1.0 + cut);
    auto b1 = -2.0 * cosine * scale;

    return {
        (1.0 + boost) * scale, b1, (1.0 - boost) * scale, b1, (1.0 - cut) * scale};
}

void applyFilter(Samples& samples, const FilterCoefficients& filter)
{
    auto state1 = 0.0;
    auto state2 = 0.0;

    for (auto& sample: samples)
    {
        auto input = sample;
        sample = filter.b0 * input + state1;
        state1 = filter.b1 * input - filter.a1 * sample + state2;
        state2 = filter.b2 * input - filter.a2 * sample;
    }
}

} // namespace IRGenerator
