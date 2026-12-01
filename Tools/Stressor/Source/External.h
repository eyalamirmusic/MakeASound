#pragma once

#include <MakeASound/Hosting/PluginDescription.h>
#include <MakeASound/Hosting/Workers/WorkerPool.h>
#include <MakeASound/Validator/Events.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace MakeASound::Stressor
{

// The external validator, run as jobs beside Stressor's own tests and reported
// as a test of its own, under this name.
inline constexpr auto auvalTestName = std::string_view("auval");

// Which external validators a run includes.
struct ExternalSelection
{
    // Apple's auval, over every Audio Unit, on macOS.
    bool auval = true;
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

} // namespace MakeASound::Stressor
