#pragma once

#include "Random.h"
#include "../Audio/Buffer.h"

namespace MakeASound::Validator
{

// Samples of `buffer` that are NaN, infinite, or subnormal (non-zero and smaller
// than the smallest normal float), across every channel.
int countNaNs(const Buffer& buffer) noexcept;
int countInfs(const Buffer& buffer) noexcept;
int countSubnormals(const Buffer& buffer) noexcept;

// Every sample of `buffer` uniform in [-1, 1), from `random`.
void fillNoise(Buffer& buffer, Random& random) noexcept;

} // namespace MakeASound::Validator
