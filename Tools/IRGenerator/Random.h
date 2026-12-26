#pragma once

#include <random>

namespace IRGenerator
{

// The same sequence on every platform, which the std distributions are not.
class Random
{
public:
    explicit Random(unsigned seed)
        : generator(seed)
    {
    }

    // In [-1, 1).
    double nextBipolar() { return generator() / 2147483648.0 - 1.0; }

    double nextSign() { return nextBipolar() < 0.0 ? -1.0 : 1.0; }

private:
    std::mt19937 generator;
};

} // namespace IRGenerator
