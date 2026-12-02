#include "Backtrace.h"

namespace MakeASound::Validator
{

Backtrace captureBacktrace() noexcept
{
    return {};
}

Backtrace withoutHostCallers(const Backtrace& backtrace)
{
    return backtrace;
}

std::string describe(const Backtrace&)
{
    return {};
}

} // namespace MakeASound::Validator
