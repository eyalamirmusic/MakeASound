#include "Random.h"

namespace MakeASound::Validator
{

namespace
{
std::uint64_t mixBits(std::uint64_t value) noexcept
{
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return value ^ (value >> 31);
}
} // namespace

Random::Random(std::uint64_t seedToUse) noexcept
    : state(seedToUse)
{
}

std::uint64_t Random::next() noexcept
{
    state += 0x9e3779b97f4a7c15ull;
    return mixBits(state);
}

float Random::nextFloat() noexcept
{
    // The top 24 bits, exactly representable as a float below 1.
    return static_cast<float>(next() >> 40) / static_cast<float>(1 << 24);
}

float Random::nextBipolar() noexcept
{
    return nextFloat() * 2.f - 1.f;
}

int Random::nextInt(int maxExclusive) noexcept
{
    if (maxExclusive <= 0)
        return 0;

    return static_cast<int>(next() % static_cast<std::uint64_t>(maxExclusive));
}

bool Random::nextBool() noexcept
{
    return (next() & 1u) != 0;
}

std::uint64_t
    seedFor(std::int64_t runSeed, std::string_view testName, int repeat) noexcept
{
    // FNV-1a over the name, so the mix depends on its text alone.
    auto hash = 0xcbf29ce484222325ull;

    for (auto character: testName)
    {
        hash ^= static_cast<unsigned char>(character);
        hash *= 0x100000001b3ull;
    }

    auto seed = mixBits(static_cast<std::uint64_t>(runSeed) ^ hash);
    return mixBits(seed + static_cast<std::uint64_t>(repeat));
}

} // namespace MakeASound::Validator
