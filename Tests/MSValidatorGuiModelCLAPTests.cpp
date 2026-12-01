// `MSValidator gui`'s model over a module holding two plugins (the CLAP
// fixture HostFixturePair): opening it lists both classes and selects the
// first, and a run validates the selected class alone.

#include "MSValidatorToolHelpers.h"

#include <GuiModel.h>

#include <ScanProtocol/ScanWorker.h>

#include <NanoTest/NanoTest.h>

#include <chrono>
#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_CLAP_DIR
#error "MAKEASOUND_HOST_FIXTURE_CLAP_DIR must name the fixtures' CLAP folder"
#endif

namespace MSValidatorGuiModelCLAPTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::MSValidator;
using namespace MSValidatorToolHelpers;

namespace
{
std::string pair()
{
    return (fs::path(MAKEASOUND_HOST_FIXTURE_CLAP_DIR) / "HostFixturePair.clap")
        .string();
}

template <typename Done>
bool driveUntil(GuiModel& model, Done done)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(2);

    while (!done())
    {
        if (std::chrono::steady_clock::now() > deadline)
            return false;

        model.poll();
        model.waitForActivity(50);
    }

    return true;
}
} // namespace

auto tPair = test("MSValidatorGuiModel/aModuleOfTwoListsBothAndRunsOne") = []
{
    auto model = GuiModel();
    model.setWorkerExecutable(MAKEASOUND_MSVALIDATOR);
    model.setScanWorkerCommand(ScanProtocol::workerCommandFor(MAKEASOUND_MSVALIDATOR));
    model.settings.seed = 0x2026;
    model.settings.skipGuiTests = true;
    model.settings.tests = {"Plugin info"};

    model.openPlugin(pair());

    check(driveUntil(model,
                     [&] { return !model.isScanning() && model.selectedPlugin(); }),
          "the scan selects a class");

    check(model.plugins().size() == 2, "both classes are listed");
    check(model.plugins()[0].path == pair() && model.plugins()[1].path == pair());
    check(model.plugins()[0].classId != model.plugins()[1].classId);
    check(model.selectedPluginRow() == 0, "the first class is selected");

    // The second class, picked from the list.
    model.selectPlugin(1);
    const auto chosen = *model.selectedPlugin();
    check(model.run());
    check(driveUntil(model, [&] { return !model.isRunning(); }), "the run finishes");

    const auto& run = model.getRun(0);
    check(run.plugin().classId == chosen.classId);
    check(run.status() == RunStatus::passed, std::string(toString(run.status())));
    check(run.session().plugins().size() == 1, "only the class picked");
    check(run.session().plugins().size() == 1
          && run.session().plugins()[0].classId == chosen.classId);
    check(run.session().report().plugins.size() == 1);
    check(run.tests().size() == 1 && run.tests()[0].test == "Plugin info");
};

} // namespace MSValidatorGuiModelCLAPTests
