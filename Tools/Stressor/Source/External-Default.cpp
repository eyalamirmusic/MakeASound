#include "External.h"

namespace MakeASound::Stressor
{

// auval is Apple's, and Audio Units exist only on macOS.
std::optional<Hosting::WorkerJob> auvalJob(const Hosting::PluginDescription&, int)
{
    return std::nullopt;
}

} // namespace MakeASound::Stressor
