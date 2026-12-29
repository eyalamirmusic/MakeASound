#pragma once

#include <Miro/Miro.h>

#include <string>

namespace ConvolutionReverb
{

// A user's file when there is a path, else the built-in response of that id.
struct IRSelection
{
    bool operator==(const IRSelection&) const = default;

    bool isFile() const noexcept { return !file.empty(); }

    MIRO_REFLECT(builtIn, file)

    std::string builtIn = "concert-hall";
    std::string file;
};

} // namespace ConvolutionReverb
