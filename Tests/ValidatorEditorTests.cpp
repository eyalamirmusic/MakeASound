// The validator's editor tests with real windows: MSValidator's own editor
// support (MSValidatorEditors: MakeASoundHostedEditor's editors in eacp
// windows), in this process, over the VST3 fixtures, both of which have an
// editor. Each editor test opens it and passes, as does the locale test's
// editor half. Where this process cannot show a window (Linux without an X11
// display or EACP_WINDOW_SYSTEM=x11, Windows' session 0) the cases skip, or
// fail when the run says it has a display (EACP_REQUIRE_DISPLAY=1).

#include "ValidatorTestHelpers.h"

#include <EditorWindows.h>

#include <eacp/Core/Utils/Environment.h>

#include <NanoTest/NanoTest.h>

#include <cstdio>
#include <filesystem>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_VST3_DIR
#error "MAKEASOUND_HOST_FIXTURE_VST3_DIR must name the fixtures' VST3 folder"
#endif

namespace ValidatorEditorTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Validator;
using namespace ValidatorTestHelpers;

namespace
{
std::string vst3Fixture(const char* name)
{
    return (std::filesystem::path(MAKEASOUND_HOST_FIXTURE_VST3_DIR)
            / (std::string(name) + ".vst3"))
        .string();
}

// False, and the case skips, where this process cannot show an editor.
bool canShowEditors(const EditorSupport& editors)
{
    if (editors.available())
        return true;

    std::printf("No editor windows here: %s\n", editors.whyUnavailable().c_str());
    check(eacp::getEnvValue("EACP_REQUIRE_DISPLAY") != "1");
    return false;
}

void checkOpensItsEditor(const std::string& path)
{
    const auto editors = MSValidator::editorSupport();

    if (!canShowEditors(editors))
        return;

    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, path);
    check(plugin.hasEditor);

    const auto results = runEditorTests(formats, plugin, editors);
    check(results.size() == editorTests().size());

    for (const auto& result: results)
    {
        if (result.status != Status::passed || mentionsText(result, "No editor"))
            printResult(result);

        check(result.status == Status::passed);
        check(!mentionsText(result, "No editor is opened"));
    }

    const auto* editor = resultNamed(results, "Editor");
    check(editor != nullptr
          && mentionsText(*editor, "Time taken to open editor (cold)")
          && mentionsText(*editor, "Time taken to open editor (warm)"));

    const auto* stress = resultNamed(results, "Editor stress");
    check(stress != nullptr
          && mentionsText(*stress, "Testing opening Editor with released processing")
          && mentionsText(*stress,
                          "Testing opening Editor with 0 sample rate and block "
                          "size"));

    const auto* locale = resultNamed(
        results, "Ensuring that the locale does not change during execution");
    check(locale != nullptr && mentionsText(*locale, "Opening editor..."));
}
} // namespace

auto tInstrument =
    test("ValidatorEditor/everyEditorTestOpensTheVST3InstrumentsEditor") = []
{ checkOpensItsEditor(vst3Fixture("HostFixtureInstrument")); };

auto tEffect = test("ValidatorEditor/everyEditorTestOpensTheVST3EffectsEditor") = []
{ checkOpensItsEditor(vst3Fixture("HostFixtureEffect")); };

// The same through every core test of a whole run with GUI tests on, at 5:
// what MSValidator's in-process mode does.
auto tWholeRun = test("ValidatorEditor/aWholeRunAtFiveOpensTheEditorAndPasses") = []
{
    const auto editors = MSValidator::editorSupport();

    if (!canShowEditors(editors))
        return;

    const auto formats = DefaultFormats();
    const auto plugin = describe(formats, vst3Fixture("HostFixtureInstrument"));
    const auto catalogue = coreTests();

    auto options = strictOptions();
    options.strictness = 5;
    options.skipGuiTests = false;

    auto results = Vector<TestResult>();

    for (const auto& job: planJobs(catalogue, {plugin}, options))
        results.add(runJob(job,
                           catalogue,
                           formats,
                           {},
                           {.name = validatorHostName},
                           editors));

    checkAllPass(results);
    check(resultNamed(results, "Editor") != nullptr);
    check(resultNamed(results, "Open editor whilst processing") != nullptr);
    check(resultNamed(results, "Editor Automation") != nullptr);
    check(resultNamed(results, "Editor stress") == nullptr);
};

} // namespace ValidatorEditorTests
