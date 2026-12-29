#include "Options.h"

#include <random>

namespace MakeASound::Validator
{

std::int64_t resolveSeed(std::int64_t seed)
{
    if (seed != 0)
        return seed;

    auto device = std::random_device();

    while (seed == 0)
    {
        auto high = static_cast<std::uint64_t>(device());
        auto low = static_cast<std::uint64_t>(device());

        // Kept positive, so it prints the same as a signed or an unsigned number.
        seed = static_cast<std::int64_t>(((high << 32) | low) >> 1);
    }

    return seed;
}

bool isDisabled(const Options& options, std::string_view name)
{
    for (const auto& disabled: options.disabledTests)
        if (disabled == name)
            return true;

    return false;
}

} // namespace MakeASound::Validator
