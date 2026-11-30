// MSValidator's auval job on macOS, over Apple's own delay (aufx:dely:appl),
// which every Mac has registered, so nothing is installed for it: auval reaches
// only registered components, and the fixtures' Audio Units are registered in a
// test process alone, never system-wide.

#include "MSValidatorToolHelpers.h"

#include <NanoTest/NanoTest.h>

#include <string>

namespace MSValidatorToolTestsMacOS
{
using namespace nano;
using namespace MSValidatorToolHelpers;

auto tAuval = test("MSValidatorTool/auvalRunsBesideTheTestsForAnAudioUnit") = []
{
    const auto json = caseFolder("auval") / "report.json";
    const auto run = runTool({"--strictness-level",
                              "1",
                              "--external",
                              "auval",
                              "--json-results",
                              json.string(),
                              "aufx:dely:appl"});
    const auto report = readJson(json);

    if (run.exitCode() != 0)
        printRun(run);

    check(run.exitCode() == 0);
    check(statusOf(report, "auval") == "passed", messagesOf(report, "auval"));
    check(statusOf(report, "Plugin info") == "passed");
    check(contains(messagesOf(report, "auval"), "AU VALIDATION SUCCEEDED"));
};

auto tNoExternal = test("MSValidatorTool/noExternalLeavesAuvalOut") = []
{
    const auto json = caseFolder("no-auval") / "report.json";
    const auto run = runTool({"--strictness-level",
                              "1",
                              "--no-external",
                              "--json-results",
                              json.string(),
                              "aufx:dely:appl"});

    check(run.exitCode() == 0);
    check(testIn(readJson(json), "auval") == nullptr);
};

} // namespace MSValidatorToolTestsMacOS
