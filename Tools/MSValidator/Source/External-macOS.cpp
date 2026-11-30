#include "External.h"

namespace MakeASound::MSValidator
{

// An Audio Unit's path is its "type:subtype:manufacturer" identifier.
std::optional<Hosting::WorkerJob> auvalJob(const Hosting::PluginDescription& plugin,
                                           int timeoutMs)
{
    const auto& id = plugin.path;

    if (plugin.format != PluginFormat::AU || id.size() != 14 || id[4] != ':'
        || id[9] != ':')
        return std::nullopt;

    auto job = Hosting::WorkerJob();
    job.executable = "/usr/bin/auval";
    job.arguments = {
        "-strict", "-v", id.substr(0, 4), id.substr(5, 4), id.substr(10, 4)};
    job.timeoutMs = timeoutMs;
    return job;
}

} // namespace MakeASound::MSValidator
