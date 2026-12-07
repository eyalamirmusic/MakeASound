// The validator's editor tests with real windows over the CLAP instrument
// fixture, whose editor comes through clap.gui (HostedCLAPEditor): each editor
// test opens it and passes. Skipped where this process cannot show a window, as
// ValidatorEditorTests.cpp's cases are.

#include "ValidatorTestHelpers.h"

#include <EditorWindows.h>

#include <eacp/Core/Utils/Environment.h>
#include <eacp/Core/Utils/FilePath.h>

#include <NanoTest/NanoTest.h>

#include <cstdio>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_CLAP_DIR
#error "MAKEASOUND_HOST_FIXTURE_CLAP_DIR must name the fixtures' CLAP folder"
#endif

namespace ValidatorEditorCLAPTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Validator;
using namespace ValidatorTestHelpers;

auto tInstrument =
    test("ValidatorEditor/everyEditorTestOpensTheCLAPInstrumentsEditor") = []
{
    const auto editors = Stressor::editorSupport();

    if (!editors.available())
    {
        std::printf("No editor windows here: %s\n",
                    editors.whyUnavailable().c_str());
        check(eacp::getEnvValue("EACP_REQUIRE_DISPLAY") != "1");
        return;
    }

    const auto formats = DefaultFormats();
    const auto plugin =
        describe(formats,
                 (eacp::FilePath(MAKEASOUND_HOST_FIXTURE_CLAP_DIR)
                  / "HostFixtureInstrument.clap")
                     .str());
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
          && mentionsText(*editor, "Time taken to open editor (warm)"));
};

} // namespace ValidatorEditorCLAPTests
