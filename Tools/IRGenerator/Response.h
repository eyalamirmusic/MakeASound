#pragma once

#include <vector>

namespace IRGenerator
{
constexpr auto sampleRate = 48000.0;

using Samples = std::vector<double>;
using Response = std::vector<Samples>;

int toSampleCount(double seconds) noexcept;
Samples makeSilence(double seconds);
double decibelsToGain(double decibels) noexcept;

// The gain at a time, for a decay that falls by 60 dB over decaySeconds.
double getDecayGain(double seconds, double decaySeconds) noexcept;

// Removes DC, fades the end to zero and sets the peak.
void finish(Response& response, double fadeSeconds);

} // namespace IRGenerator
