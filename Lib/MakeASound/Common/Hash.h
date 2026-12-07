#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace MakeASound
{

namespace Detail
{
// Each char is hashed as its unsigned byte, whatever char's signedness.
template <class Hash, Hash offsetBasis, Hash prime, class Range>
constexpr Hash fnv1a(const Range& range) noexcept
{
    auto hash = offsetBasis;

    for (auto element: range)
    {
        hash ^= static_cast<std::uint8_t>(element);
        hash *= prime;
    }

    return hash;
}
} // namespace Detail

constexpr std::uint32_t fnv1a32(std::string_view text) noexcept
{
    return Detail::fnv1a<std::uint32_t, 2166136261u, 16777619u>(text);
}

constexpr std::uint32_t fnv1a32(std::span<const std::uint8_t> bytes) noexcept
{
    return Detail::fnv1a<std::uint32_t, 2166136261u, 16777619u>(bytes);
}

constexpr std::uint64_t fnv1a64(std::string_view text) noexcept
{
    return Detail::fnv1a<std::uint64_t, 14695981039346656037ull, 1099511628211ull>(
        text);
}

constexpr std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes) noexcept
{
    return Detail::fnv1a<std::uint64_t, 14695981039346656037ull, 1099511628211ull>(
        bytes);
}

} // namespace MakeASound
