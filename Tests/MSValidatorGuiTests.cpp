// `MSValidator gui [<plugin>]` and a bare `MSValidator`, as main() recognises
// them (GuiCommand.h): the window's command line, and that a worker's is never
// taken for it. No window.

#include <GuiCommand.h>
#include <WorkerProtocol.h>

#include <ScanProtocol/ScanWorker.h>

#include <NanoTest/NanoTest.h>

#include <string>

namespace MSValidatorGuiTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::MSValidator;

namespace
{
using Arguments = Vector<std::string>;

auto tGui = test("MSValidatorGui/guiFirstIsTheWindow") = []
{
    check(isGuiCommandLine(Arguments {"gui"}));
    check(isGuiCommandLine(Arguments {"gui", "/path/to/Gain.vst3"}));
};

// No arguments at all is the window too (where one can show; main() falls back
// to the command line elsewhere).
auto tEmpty = test("MSValidatorGui/noArgumentsIsTheWindow") = []
{
    check(isGuiCommandLine(Arguments {}));
};

auto tNotGui = test("MSValidatorGui/otherCommandLinesAreNot") = []
{
    check(!isGuiCommandLine(Arguments {"validate"}));
    check(!isGuiCommandLine(Arguments {"/path/to/Gain.vst3"}));
    check(!isGuiCommandLine(Arguments {"--help"}));
    check(!isGuiCommandLine(Arguments {"--strictness-level", "5"}));
    check(!isGuiCommandLine(Arguments {"validate", "gui"}));
    check(!isGuiCommandLine(Arguments {"list-tests"}));
    check(!isGuiCommandLine(Arguments {"/path/to/gui"}));
    check(!isGuiCommandLine(Arguments {"--gui"}));
};

// A worker is recognised by its argument anywhere on the line, so a line that
// carries one is a worker's whatever comes first.
auto tWorkers = test("MSValidatorGui/aWorkerIsNeverTheWindow") = []
{
    check(!isGuiCommandLine(
        Arguments {"gui", std::string(ScanProtocol::scanArgument), "x.vst3"}));
    check(!isGuiCommandLine(
        Arguments {"gui", std::string(validateArgument), "request"}));
    check(!isGuiCommandLine(Arguments {"gui", std::string(aaxvalArgument), "x"}));

    check(!isGuiCommandLine(
        Arguments {std::string(ScanProtocol::scanArgument), "x.vst3"}));
    check(!isGuiCommandLine(Arguments {std::string(validateArgument), "request"}));
    check(!isGuiCommandLine(Arguments {std::string(aaxvalArgument), "x"}));
};

auto tPath = test("MSValidatorGui/thePluginIsKept") = []
{
    const auto launch = parseGuiCommandLine(Arguments {"/path/to/Gain.vst3"});
    check(!launch.exitCode.has_value());
    check(launch.request.pluginPath == "/path/to/Gain.vst3");

    const auto none = parseGuiCommandLine(Arguments {});
    check(!none.exitCode.has_value());
    check(none.request.pluginPath.empty());
};

auto tHelp = test("MSValidatorGui/helpAndBadArgumentsOpenNothing") = []
{
    check(parseGuiCommandLine(Arguments {"--help"}).exitCode == 0);
    check(parseGuiCommandLine(Arguments {"--no-such-option"}).exitCode == 2);
    check(parseGuiCommandLine(Arguments {"a.vst3", "b.vst3"}).exitCode == 2);
};
} // namespace
} // namespace MSValidatorGuiTests
