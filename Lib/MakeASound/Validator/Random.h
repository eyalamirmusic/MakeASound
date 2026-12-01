#pragma once

#include <cstdint>
#include <string_view>

namespace MakeASound::Validator
{

// The validator's random numbers: SplitMix64, written out rather than taken from
// <random>, whose distributions differ between standard libraries, so one seed
// gives the same sequence on every platform and a failure found on one machine
// reproduces on another. Not for cryptography.
class Random
{
public:
    explicit Random(std::uint64_t seedToUse) noexcept;

    std::uint64_t next() noexcept;

    // Uniform in [0, 1).
    float nextFloat() noexcept;

    // Uniform in [-1, 1).
    float nextBipolar() noexcept;

    // Uniform in [0, maxExclusive); 0 when maxExclusive is not positive.
    int nextInt(int maxExclusive) noexcept;

    bool nextBool() noexcept;

private:
    std::uint64_t state;
};

// The seed of one test's sequence: the run's seed mixed with the test's name and
// the repeat, so every test gets a sequence of its own (pluginval hands every test
// the same one), and a test's sequence does not move when another test is added,
// removed or reordered.
std::uint64_t
    seedFor(std::int64_t runSeed, std::string_view testName, int repeat) noexcept;

} // namespace MakeASound::Validator
