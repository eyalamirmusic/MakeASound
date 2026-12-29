#pragma once

#include <MakeASound/Common/FilePath.h>
#include <MakeASound/MakeASoundCore.h>

#include <string>
#include <string_view>

namespace ConvolutionReverb
{

// The id is what saved state holds.
struct BuiltInIR
{
    MakeASound::Span<const std::uint8_t> getFlac() const;
    std::string getLabel() const;

    std::string_view id;
    std::string_view name;
    std::string_view fileName;
    double seconds = 0.0;
};

// From the shortest to the longest.
MakeASound::Span<const BuiltInIR> getBuiltInIRs() noexcept;

// -1 for an id that names none.
int findBuiltInIR(std::string_view id) noexcept;

} // namespace ConvolutionReverb
