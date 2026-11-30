#include "External.h"

namespace MakeASound::MSValidator
{

// auval is Apple's, and Audio Units exist only on macOS.
std::optional<Hosting::WorkerJob> auvalJob(const Hosting::PluginDescription&, int)
{
    return std::nullopt;
}

} // namespace MakeASound::MSValidator
