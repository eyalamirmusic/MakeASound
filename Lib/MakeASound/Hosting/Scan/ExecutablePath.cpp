#include "ExecutablePath.h"
#include "../PathText.h"

#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/Utils/Files.h>

namespace MakeASound::Hosting
{

std::string executablePathFromPlatform()
{
    return eacp::Files::executablePath().str();
}

std::string currentExecutablePath()
{
    const auto& arguments = eacp::Apps::getAppEnvironment().commandLineArgs;

    const auto own = arguments.size() > 0 && !arguments[0].empty()
                         ? arguments[0]
                         : executablePathFromPlatform();

    const auto asGiven = FilePath::fromNative(own);

    // A bare name came off PATH; see the header for why it stays bare.
    if (asGiven.parentDirectory().empty())
        return own;

    // std::filesystem::absolute underneath, as before: "." and ".." stay on
    // POSIX and go on Windows.
    const auto absolute = eacp::Files::absolute(asGiven);

    return absolute.empty() ? own : pathText(absolute);
}

} // namespace MakeASound::Hosting
