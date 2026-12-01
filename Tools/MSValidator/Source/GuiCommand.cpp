#include "GuiCommand.h"
#include "WorkerProtocol.h"

#include <ScanProtocol/ScanWorker.h>

#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/App/Args.h>

#include <algorithm>
#include <string_view>

namespace MakeASound::MSValidator
{

namespace
{
// Every argument a worker's command line is recognised by, anywhere in it.
bool isWorkerArgument(const std::string& argument)
{
    return argument == ScanProtocol::scanArgument || argument == validateArgument
           || argument == aaxvalArgument;
}

Vector<std::string> storedArguments()
{
    const auto& stored = eacp::Apps::getAppEnvironment().commandLineArgs;
    auto arguments = Vector<std::string>();

    for (auto i = 1; i < static_cast<int>(stored.size()); ++i)
        arguments.add(stored[i]);

    return arguments;
}
} // namespace

bool isGuiCommandLine(const Vector<std::string>& arguments)
{
    if (arguments.empty())
        return true;

    if (arguments[0] != guiCommand)
        return false;

    return std::none_of(arguments.begin(), arguments.end(), isWorkerArgument);
}

GuiLaunch parseGuiCommandLine(const Vector<std::string>& arguments)
{
    auto launch = GuiLaunch();
    auto cli = eacp::Args::Parser {
        "MSValidator gui",
        "Opens MSValidator's window, with the plugin given (a bundle, a "
        "plugin file or an AU type:subtype:manufacturer) ready to validate."};
    cli.positional(launch.request.pluginPath, "plugin", "the plugin to open with");

    launch.exitCode = cli.exitCodeFor(cli.parse(arguments));
    return launch;
}

std::optional<GuiLaunch> requestedGui()
{
    auto arguments = storedArguments();

    if (!isGuiCommandLine(arguments))
        return std::nullopt;

    if (arguments.empty())
    {
        auto launch = GuiLaunch();
        launch.implicit = true;
        return launch;
    }

    arguments.erase(arguments.begin());
    return parseGuiCommandLine(arguments);
}

} // namespace MakeASound::MSValidator
