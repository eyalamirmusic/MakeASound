#include "External.h"
#include "WorkerProtocol.h"

#include <cstdio>

namespace MakeASound::MSValidator
{

// A build without MakeASoundPluginval (no eacp-network) has no aaxval driver:
// the job reports that as its error rather than the run failing.
std::optional<int> runAAXWorkerIfRequested()
{
    if (!storedArgumentAfter(aaxvalArgument).has_value())
        return std::nullopt;

    auto finished = Validator::Event();
    finished.kind = Validator::EventKind::finished;
    finished.test = std::string(aaxvalTestName);
    finished.status = Validator::Status::error;
    finished.text = "this MSValidator was built without MakeASoundPluginval, "
                    "which drives aaxval";

    auto started = finished;
    started.kind = Validator::EventKind::started;
    started.text.clear();

    printEvent(started);
    printEvent(finished);
    return static_cast<int>(ValidateWorkerExit::ok);
}

} // namespace MakeASound::MSValidator
