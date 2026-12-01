#pragma once

#include "Editors.h"
#include "Events.h"
#include "Options.h"
#include "Test.h"
#include "../Hosting/FormatManager.h"

#include <Miro/Reflection/ReflectMacro.h>

#include <cstdint>
#include <string>

namespace MakeASound::Validator
{

// One unit of work: one test, one plugin, one repeat, under the run's options
// and resolved seed. What a scheduler hands a worker process, reflected so it
// crosses as JSON; the test is named, so a worker needs only its own catalogue.
struct Job
{
    MIRO_REFLECT(test, plugin, options, seed, repeat)

    std::string test;
    Hosting::PluginDescription plugin;
    Options options;
    std::int64_t seed = 0;
    int repeat = 0;
};

// The name the validator introduces itself to a plugin by.
inline constexpr auto validatorHostName = "MSValidator";

// Runs one job in THIS process, on the calling thread, which must be the message
// thread with eacp's event loop available, and reports through `sink` as it goes
// (started, the log and failures, finished) and through the result it returns,
// which is those same events folded by ResultBuilder.
//
// The test gets a plugin of its own, loaded on first use and destroyed when it
// ends. A test that `reasonNotToRun` rules out is skipped without loading
// anything; one the catalogue does not have is an error. The C locale is set
// back to the one the job started under when it ends (ScopedLocaleRestore), so
// a plugin that changes it cannot leak that into the next job. A plugin that
// crashes or hangs takes this process with it: running jobs where that does not
// matter is the caller's business (a worker process per job, or per plugin).
//
// `editors` is what the editor tests open editors with; without it they treat
// the plugin as one with no editor (EditorSupport). Its factory, when set, is
// the HostInfo::editors every load of the job gets.
TestResult runJob(const Job& job,
                  const Catalogue& catalogue,
                  const Hosting::FormatManager& formats,
                  const EventSink& sink = {},
                  const Hosting::HostInfo& host = {.name = validatorHostName},
                  const EditorSupport& editors = {});

// Every job a run makes, in order: each test of `catalogue` that runs for each
// plugin (reasonNotToRun is empty), `repeats` times, plugin by plugin in the
// catalogue's order, or the whole list shuffled by the seed with
// Options::randomise. `options.seed` must already be resolved (resolveSeed).
Vector<Job> planJobs(const Catalogue& catalogue,
                     const Vector<Hosting::PluginDescription>& plugins,
                     const Options& options);

} // namespace MakeASound::Validator
