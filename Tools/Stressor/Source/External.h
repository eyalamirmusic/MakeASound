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

// The external validators, run as jobs beside Stressor's own tests and
// reported as tests of their own, under these names.
inline constexpr auto auvalTestName = std::string_view("auval");
inline constexpr auto vst3ValidatorTestName = std::string_view("vst3 validator");

// Steinberg's validator runs where pluginval runs it: at strictness 5 and up,
// with its extensive tests (-e) above 5.
inline constexpr auto vst3ValidatorLevel = 5;

// Which external validators a run includes.
struct ExternalSelection
{
    // Apple's auval, over every Audio Unit, on macOS.
    bool auval = true;

    // Steinberg's VST 3 validator, over every VST3 at strictness 5 and up. Off
    // unless asked for (--external vst3validator), and only in a build that
    // has it (MAKEASOUND_BUILD_VST3_VALIDATOR).
    bool vst3Validator = false;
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

// The worker mode that runs Steinberg's validator: `Stressor
// --makeasound-vst3validator <validator arguments>`, never in Stressor's own
// process (VST3ValidatorWorker.h).
inline constexpr auto vst3ValidatorArgument =
    std::string_view("--makeasound-vst3validator");

// Whether Stressor has Steinberg's validator built in
// (MAKEASOUND_BUILD_VST3_VALIDATOR, Tools/Stressor/VST3Validator.cmake).
bool vst3ValidatorBuiltIn();

// Why vst3ValidatorBuiltIn() is false, for the run's skip message.
std::string vst3ValidatorUnavailableReason();

// What a "vst3 validator" job runs, as pluginval 286684f runs it: `executable`
// (a Stressor) as the validator worker over the plugin's module, `-e` above
// strictness 5, `-q` unless verbose, with stderr merged into stdout. Nullopt
// for a plugin that is not a VST3, or with no executable.
std::optional<Hosting::WorkerJob> vst3ValidatorJob(
    const Hosting::PluginDescription& plugin,
    const std::string& executable,
    int strictness,
    bool verbose,
    int timeoutMs);

// What a vst3 validator job came to, as the test named "vst3 validator":
// passed when it exits 0 (pluginval's only criterion), failed when it exits
// otherwise, an error when it never ran to an answer (not launched, killed,
// crashed).
Validator::TestResult judgeVST3Validator(const Hosting::WorkerResult& result,
                                         std::int64_t seed,
                                         int timeoutMs);

} // namespace MakeASound::Stressor
