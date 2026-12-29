#include "Events.h"

namespace MakeASound::Validator
{

std::string_view toString(Status status) noexcept
{
    switch (status)
    {
        case Status::passed:
            return "passed";
        case Status::failed:
            return "failed";
        case Status::error:
            return "error";
        case Status::skipped:
            return "skipped";
    }

    return "error";
}

void ResultBuilder::add(const Event& event)
{
    switch (event.kind)
    {
        case EventKind::started:
            built.test = event.test;
            built.seed = event.seed;
            built.repeat = event.repeat;
            break;

        case EventKind::log:
        case EventKind::failure:
            built.messages.add(event.text);
            break;

        case EventKind::finished:
            built.status = event.status;
            built.passes = event.passes;
            built.failures = event.failures;
            built.durationMs = event.durationMs;

            if (!event.text.empty())
                built.messages.add(event.text);

            finished = true;
            break;

        case EventKind::progress:
            break;
    }
}

void ResultBuilder::finishAsError(std::string_view reason, std::int64_t durationMs)
{
    built.status = Status::error;
    built.durationMs = durationMs;
    built.messages.add(std::string(reason));
    finished = true;
}

} // namespace MakeASound::Validator
