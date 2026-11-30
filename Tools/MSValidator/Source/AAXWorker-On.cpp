#include "External.h"
#include "WorkerProtocol.h"

#include <MakeASound/Hosting/Scan/WorkerProcess.h>
#include <MakeASound/Plugin/Validation/AAXValidator.h>

#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace MakeASound::MSValidator
{

namespace
{
Validator::Event aaxvalEvent(Validator::EventKind kind)
{
    auto event = Validator::Event();
    event.kind = kind;
    event.test = std::string(aaxvalTestName);
    return event;
}
} // namespace

// Runs MakeASoundPluginval's aaxval driver, which feeds DigiShell a script on
// its stdin and blocks until dsh answers, in this worker process, and reports
// it as one job: the parent needs no thread of its own for it, and runs one at
// a time (dsh listens on a fixed port).
std::optional<int> runAAXWorkerIfRequested()
{
    const auto bundle = storedArgumentAfter(aaxvalArgument);

    if (!bundle.has_value())
        return std::nullopt;

    auto tools = storedArgumentAfter("--aax-tools").value_or("");

    if (tools.empty())
        if (const auto* fromEnvironment = std::getenv("MAKEASOUND_AAX_TOOLS"))
            tools = fromEnvironment;

    if (bundle->empty() || tools.empty())
    {
        std::fprintf(stderr,
                     "%.*s needs a bundle and --aax-tools <folder>\n",
                     static_cast<int>(aaxvalArgument.size()),
                     aaxvalArgument.data());
        return static_cast<int>(ValidateWorkerExit::badRequest);
    }

    Hosting::prepareWorkerProcess();
    printEvent(aaxvalEvent(Validator::EventKind::started));

    auto options = Pluginval::Options();
    options.aaxTools = eacp::FilePath(tools);

    const auto result = Pluginval::validateAAX(eacp::FilePath(*bundle), options);
    auto log = std::istringstream(result.log);

    for (auto line = std::string(); std::getline(log, line);)
    {
        if (line.empty())
            continue;

        auto event = aaxvalEvent(Validator::EventKind::log);
        event.text = line;
        printEvent(event);
    }

    auto finished = aaxvalEvent(Validator::EventKind::finished);
    finished.status =
        result.passed ? Validator::Status::passed : Validator::Status::failed;
    finished.passes = result.passed ? 1 : 0;
    finished.failures = result.passed ? 0 : 1;
    finished.durationMs = static_cast<std::int64_t>(result.seconds * 1000.0);

    if (!result.passed)
        finished.text =
            "FAILED: aaxval (exit code " + std::to_string(result.exitCode) + ")";

    printEvent(finished);
    return static_cast<int>(ValidateWorkerExit::ok);
}

} // namespace MakeASound::MSValidator
