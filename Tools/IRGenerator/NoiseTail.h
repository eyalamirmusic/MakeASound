#pragma once

#include "Random.h"
#include "Response.h"

#include <functional>

namespace IRGenerator
{

struct DecayTimes
{
    double low;
    double high;
};

// Called with the time and the decay time of one frequency band, both in seconds.
using Envelope = std::function<double(double, double)>;

// Noise in frequency bands, each shaped by the envelope with its own decay time.
Samples makeShapedNoise(double seconds,
                        DecayTimes decay,
                        Random& random,
                        const Envelope& envelope);

} // namespace IRGenerator
