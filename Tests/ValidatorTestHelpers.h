#pragma once

// What the validator's self-tests share: a fixture described by a scan, every
// core test run against it in this process, and a check that each result is
// the one expected, printing the log of any that is not.

#include <MakeASound/Validator/MakeASoundValidator.h>

#include <NanoTest/NanoTest.h>

#include <cstdio>
#include <string>
#include <string_view>

namespace ValidatorTestHelpers
{
using namespace MakeASound;

struct DefaultFormats : Hosting::FormatManager
{
    DefaultFormats() { addDefaultFormats(); }
};

// The one class `target` holds, by a scan in this process, which sets back any
// C locale the plugin switched to, as MSValidator's in-process discovery does.
inline Hosting::PluginDescription describe(const Hosting::FormatManager& formats,
                                           const std::string& target)
{
    const auto locale = Validator::ScopedLocaleRestore();
    auto scan = formats.scanTarget(target).scan;
    nano::check(scan.classes.size() == 1);
    return scan.classes.empty() ? Hosting::PluginDescription() : scan.classes[0];
}

// Strictness 10 over two rates and two block sizes, so every core test but the
// editor tests runs and the suite stays quick. The editor tests are skipped
// here (at 10 "Editor Automation" alone takes 10 s); their own cases run them
// (ValidatorTests.cpp without editor support, ValidatorEditorTests.cpp with
// windows), and editorOptions() is theirs.
inline Validator::Options strictOptions()
{
    auto options = Validator::Options();
    options.strictness = 10;
    options.seed = 20261130;
    options.sampleRates = {44100.0, 96000.0};
    options.blockSizes = {64, 512};
    options.timeoutMs = 120000;
    options.skipGuiTests = true;
    return options;
}

// For one editor test: GUI tests on, at the test's own level but at least 5,
// so "Editor Automation" makes its 100 rounds rather than 1000, and verbose,
// so the editor's opening times are logged.
inline Validator::Options editorOptions(const Validator::Test& test)
{
    auto options = strictOptions();
    options.skipGuiTests = false;
    options.strictness = test.level > 5 ? test.level : 5;
    options.verbose = true;
    return options;
}

// The catalogue's tests that open an editor, the locale test (whose editor
// half opens one) last.
inline Vector<Validator::Test> editorTests()
{
    auto tests = Vector<Validator::Test>();
    const auto catalogue = Validator::coreTests();

    for (const auto& test: catalogue)
        if (test.needsGui)
            tests.add(test);

    for (const auto& test: catalogue)
        if (test.name == "Ensuring that the locale does not change during execution")
            tests.add(test);

    return tests;
}

// Whether any of `result`'s messages holds `text`.
inline bool mentionsText(const Validator::TestResult& result, std::string_view text)
{
    for (const auto& line: result.messages)
        if (line.find(text) != std::string::npos)
            return true;

    return false;
}

// Each of editorTests() run alone over `plugin` with `editors` (and its
// editorOptions()), in this process.
inline Vector<Validator::TestResult>
    runEditorTests(const Hosting::FormatManager& formats,
                   const Hosting::PluginDescription& plugin,
                   const Validator::EditorSupport& editors)
{
    const auto catalogue = Validator::coreTests();
    auto results = Vector<Validator::TestResult>();

    for (const auto& test: editorTests())
    {
        const auto job = Validator::Job {.test = test.name,
                                         .plugin = plugin,
                                         .options = editorOptions(test),
                                         .seed = 42};

        results.add(Validator::runJob(job,
                                      catalogue,
                                      formats,
                                      {},
                                      {.name = Validator::validatorHostName},
                                      editors));
    }

    return results;
}

// Every core test that runs for `plugin` under `options`, in this process.
inline Vector<Validator::TestResult>
    validate(const Hosting::FormatManager& formats,
             const Hosting::PluginDescription& plugin,
             const Validator::Options& options = strictOptions())
{
    const auto catalogue = Validator::coreTests();
    auto results = Vector<Validator::TestResult>();

    for (const auto& job: Validator::planJobs(catalogue, {plugin}, options))
        results.add(Validator::runJob(job, catalogue, formats));

    return results;
}

inline void printResult(const Validator::TestResult& result)
{
    std::printf("%s: %s\n",
                result.test.c_str(),
                std::string(Validator::toString(result.status)).c_str());

    for (const auto& line: result.messages)
        std::printf("    %s\n", line.c_str());
}

// Every result passed, except "Allocations during process", which may also be
// skipped where this binary cannot watch the heap (Windows).
inline void checkAllPass(const Vector<Validator::TestResult>& results)
{
    nano::check(!results.empty());

    for (const auto& result: results)
    {
        auto ok = result.status == Validator::Status::passed
                  || (result.status == Validator::Status::skipped
                      && result.test == "Allocations during process"
                      && !Validator::allocationChecking().available);

        if (!ok)
            printResult(result);

        nano::check(ok);
    }
}

inline const Validator::TestResult*
    resultNamed(const Vector<Validator::TestResult>& results, std::string_view name)
{
    for (const auto& result: results)
        if (result.test == name)
            return &result;

    return nullptr;
}

} // namespace ValidatorTestHelpers
