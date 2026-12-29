#pragma once

#include "NoiseTail.h"

namespace IRGenerator
{

struct Reflections
{
    int count = 0;
    double spanSeconds = 0.0;
    double gain = 0.0;
};

struct RoomSettings
{
    unsigned seed;
    int numChannels;
    double seconds;
    DecayTimes decay;
    double preDelaySeconds;
    double buildUpSeconds;
    double lowestFrequency;
    double highestFrequency;
    Reflections reflections;
};

Response makeRoom(const RoomSettings& settings);

} // namespace IRGenerator
