#include "DpiAwareness.h"

namespace MakeASound::Validator
{

bool hasDpiAwarenessTest() noexcept
{
    return false;
}

ScopedDpiAwarenessDisabler::ScopedDpiAwarenessDisabler() = default;
ScopedDpiAwarenessDisabler::~ScopedDpiAwarenessDisabler() = default;

} // namespace MakeASound::Validator
