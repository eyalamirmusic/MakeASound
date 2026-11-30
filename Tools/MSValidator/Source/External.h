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
inline constexpr auto vst3ValidatorTestName = std::string_view("vst3 validator");

// Steinberg's validator runs where pluginval runs it: at strictness 5 and up,
// with its extensive tests (-e) above 5.
inline constexpr auto vst3ValidatorLevel = 5;

// Which external validators a run includes.
struct ExternalSelection
{
    // Apple's auval, over every Audio Unit, on macOS.
    bool auval = true;

    // Avid's aaxval, over every .aaxplugin, only with the user's own AAX
    // Validator folder (--aax-tools): it is under NDA, never fetched.
    bool aaxval = true;

    // Steinberg's VST 3 validator, over every VST3 at strictness 5 and up.
    bool vst3Validator = true;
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

// Steinberg's validator (vst3validator, built from the VST 3 SDK beside this
// executable, Tools/MSValidator/VST3Validator.cmake): its path when this build
// has one and it is there, nullopt otherwise.
std::optional<std::string> vst3ValidatorExecutable();

// What a "vst3 validator" job runs, as pluginval 286684f runs it: the validator
// over the plugin's module, `-e` above strictness 5, `-q` unless verbose, with
// stderr merged into stdout. Nullopt for a plugin that is not a VST3.
std::optional<Hosting::WorkerJob> vst3ValidatorJob(
    const Hosting::PluginDescription& plugin,
    const std::string& executable,
    int strictness,
    bool verbose,
    int timeoutMs);

// What a vst3 validator job came to, as the test named "vst3 validator":
// passed when it exits 0 (pluginval's only criterion), failed when it exits
// otherwise, an error when it never ran to an answer.
Validator::TestResult judgeVST3Validator(const Hosting::WorkerResult& result,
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
