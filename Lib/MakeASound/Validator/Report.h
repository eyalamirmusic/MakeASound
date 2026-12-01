#pragma once

#include "Events.h"
#include "Options.h"
#include "../Hosting/PluginDescription.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace MakeASound::Validator
{

// The version written into every report, where pluginval writes its own.
inline constexpr auto validatorVersion = "MSValidator 0.1.0";

// Counts over a set of results. `tests` is what ran (passed, failed and errors),
// as pluginval counts; `skipped` is apart.
struct Summary
{
    int tests = 0;
    int passed = 0;
    int failed = 0;
    int errors = 0;
    int skipped = 0;
};

Summary summarise(const Vector<TestResult>& results);

// Everything one plugin came to, in the order its results arrived.
struct PluginReport
{
    Hosting::PluginDescription plugin;
    Vector<TestResult> results;

    // What went wrong outside any test, as lines of text: a worker that
    // finished every test it was given and then crashed, exited badly or hung
    // on its way out (at exit, or unloading the plugin). Not a failure: no
    // summary counts them and they change no exit code.
    Vector<std::string> warnings;

    // Wall clock from its first job's start to its last one's end, which with
    // parallel jobs is less than the sum of their durations.
    std::int64_t durationMs = 0;
};

// A whole run, every plugin's results with what produced them.
struct RunReport
{
    // The command line that reproduces the run, as the reports quote it.
    std::string command;

    // ISO 8601, UTC (currentTimestamp()).
    std::string startTime;
    std::int64_t durationMs = 0;

    // With the seed resolved.
    Options options;

    Vector<PluginReport> plugins;

    // The report of the plugin with `description`'s path and class id, made on
    // first ask.
    PluginReport& reportFor(const Hosting::PluginDescription& description);
};

// Now, as "2026-11-30T12:34:56Z".
std::string currentTimestamp();

// JUnit XML over every plugin: one <testsuite> per plugin under one
// <testsuites>, one <testcase> per result with classname "pluginval.validate"
// as pluginval writes it, so a CI that reads pluginval's reads this. A plugin's
// warnings go in its <testsuite>'s own <system-err>, one per line, after its
// testcases: no testcase, so no count a CI compares moves.
std::string toJUnitXml(const RunReport& report);

// pluginval's JSON report for one plugin: pluginval_version, command, target,
// start_time, duration_ms, properties, summary {tests, passed, failed, errors}
// and tests [{name, status, duration_ms, messages}]. Additions it does not
// have: summary.skipped, each test's seed and repeat, skipped tests listed with
// status "skipped" (outside summary.tests), and a top-level "warnings" array of
// text (PluginReport::warnings; empty for a clean run).
std::string toPluginvalJson(const RunReport& report, int pluginIndex);

// A human-readable log of the whole run, pluginval's console output in spirit.
std::string toTextLog(const RunReport& report);

} // namespace MakeASound::Validator
