#pragma once

#include <array>
#include <string>

namespace MakeASound::Validator
{

struct Backtrace
{
    bool operator==(const Backtrace& other) const noexcept
    {
        return depth == other.depth && frames == other.frames;
    }

    std::array<void*, 48> frames {};
    int depth = 0;
};

Backtrace captureBacktrace() noexcept;

Backtrace withoutHostCallers(const Backtrace& backtrace);

std::string describe(const Backtrace& backtrace);

} // namespace MakeASound::Validator
