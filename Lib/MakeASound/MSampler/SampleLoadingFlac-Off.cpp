#include "SampleLoading.h"

namespace MakeASound::MSampler
{

SamplePtr loadFlac(Files::ByteSource&)
{
    return nullptr;
}

SamplePtr loadFlac(Span<const std::uint8_t>)
{
    return nullptr;
}

bool canLoadFlac() noexcept
{
    return false;
}

} // namespace MakeASound::MSampler
