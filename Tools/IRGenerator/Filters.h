#pragma once

#include "Response.h"

#include <numbers>

namespace IRGenerator
{
constexpr auto butterworthQ = 1.0 / std::numbers::sqrt2;

struct FilterCoefficients
{
    double b0;
    double b1;
    double b2;
    double a1;
    double a2;
};

FilterCoefficients makeLowPass(double frequency, double q = butterworthQ);
FilterCoefficients makeHighPass(double frequency, double q = butterworthQ);
FilterCoefficients makePeak(double frequency, double q, double decibels);

void applyFilter(Samples& samples, const FilterCoefficients& filter);

} // namespace IRGenerator
