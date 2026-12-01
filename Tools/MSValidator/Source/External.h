#pragma once

#include <MakeASound/Hosting/PluginDescription.h>
#include <MakeASound/Hosting/Workers/WorkerPool.h>
#include <MakeASound/Validator/Events.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace MakeASound::MSValidator
{

// The external validators, run as jobs beside MSValidator's own tests and
// reported as tests of their own, under these names.
inline constexpr auto auvalTestName = std::string_view("auval");
inline constexpr auto aaxvalTestName = std::string_view("aaxval");

// Which external validators a run includes.
struct ExternalSelection
{
    // Apple's auval, over every Audio Unit, on macOS.
    bool auval = true;

    // Avid's aaxval, over every .aaxplugin, only with the user's own AAX
    // Validator folder (--aax-tools): it is under NDA, never fetched.
    bool aaxval = true;
};

// auval over a REGISTERED Audio Unit, `auval -strict -v type subtype
// manufacturer`, as a job the pool runs directly: auval is its own process, so
// it needs no worker of ours, and a component is looked up in the system's
// registry, never installed. Nullopt off macOS (External-Default.cpp) or for a
// plugin that is not an Audio Unit. One TU per platform.
std::optional<Hosting::WorkerJob> auvalJob(const Hosting::PluginDescription& plugin,
                                           int timeoutMs);

// What an auval job came to, as the test named "auval": passed when it exits 0
// and says "AU VALIDATION SUCCEEDED", failed when it ran and said otherwise, an
// error when it never ran to an answer (not launched, killed, crashed).
Validator::TestResult judgeAuval(const Hosting::WorkerResult& result,
                                 std::int64_t seed,
                                 int timeoutMs);

// The description an .aaxplugin is reported under: no host format loads AAX,
// so it is the bundle itself.
Hosting::PluginDescription describeAAXBundle(const std::string& bundle);

// Whether `path` names an .aaxplugin bundle.
bool isAAXBundle(std::string_view path);

// The aaxval worker mode (WorkerProtocol.h, aaxvalArgument) when the stored
// command line asks for it; nullopt when it does not. Runs
// MakeASoundPluginval's validateAAX (AAXWorker-On.cpp), or reports that this
// build has no aaxval driver (AAXWorker-Off.cpp).
std::optional<int> runAAXWorkerIfRequested();

} // namespace MakeASound::MSValidator
