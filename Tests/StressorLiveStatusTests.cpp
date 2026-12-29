// Stressor's live status line without a terminal: the jobs in flight, oldest
// first, named under their plugin once when they share one, each with its clock,
// and cut to the terminal's width.

#include <LiveStatus.h>

#include <NanoTest/NanoTest.h>

#include <string>
#include <string_view>

namespace StressorLiveStatusTests
{
using namespace nano;
using namespace MakeASound::Stressor;

auto tEmpty = test("StressorLiveStatus/nothingRunningDrawsNothing") = []
{
    auto jobs = RunningJobs();
    check(jobs.empty());
    check(jobs.statusLine(0, 10, 0, 80).empty());

    jobs.started("a", "Gain (VST3)", "Plugin info", 0);
    jobs.finished("a");
    check(jobs.empty());
    check(jobs.statusLine(1, 10, 0, 80).empty());

    // A key that is not running is ignored.
    jobs.finished("nothing");
    check(jobs.empty());
};

auto tOnePlugin = test("StressorLiveStatus/onePluginsJobsNameItOnce") = []
{
    auto jobs = RunningJobs();
    jobs.started("a", "Gain (VST3)", "Plugin info", 1000);
    jobs.started("b", "Gain (VST3)", "Bus layout", 3000);

    const auto line = jobs.statusLine(3, 14, 5500, 200);
    check(line == "[3/14] running 2 of Gain (VST3): Plugin info 4s, Bus layout 2s",
          line);
    check(jobs.size() == 2);
};

auto tSeveralPlugins = test("StressorLiveStatus/severalPluginsNameEachJobs") = []
{
    auto jobs = RunningJobs();
    jobs.started("a", "Gain (VST3)", "Plugin info", 0);
    jobs.started("b", "Synth (CLAP)", "Automation", 0);

    const auto line = jobs.statusLine(0, 4, 999, 200);
    check(line
              == "[0/4] running 2: Gain (VST3): Plugin info 0s, Synth (CLAP): "
                 "Automation 0s",
          line);
};

auto tOrder = test("StressorLiveStatus/theOldestJobComesFirst") = []
{
    auto jobs = RunningJobs();
    jobs.started("a", "P", "First", 0);
    jobs.started("b", "P", "Second", 0);
    jobs.started("c", "P", "Third", 0);

    // A finished job leaves its place; one started again goes to the end.
    jobs.finished("b");
    jobs.started("a", "P", "First", 2000);

    const auto line = jobs.statusLine(1, 3, 2000, 200);
    check(line == "[1/3] running 2 of P: Third 2s, First 0s", line);
};

auto tWidth = test("StressorLiveStatus/theLineFitsTheTerminal") = []
{
    auto jobs = RunningJobs();
    jobs.started("a", "Gain (VST3)", "Plugin info", 0);
    jobs.started("b", "Gain (VST3)", "Open editor whilst processing", 0);

    const auto full = jobs.statusLine(0, 2, 0, 500);
    const auto cut = jobs.statusLine(0, 2, 0, 40);

    // One column short of the width, ending "..." where the jobs are cut.
    check(cut.size() == 39, cut);
    check(cut.ends_with("..."), cut);
    check(full.starts_with(cut.substr(0, 36)), cut);

    // A line that fits is left whole.
    check(jobs.statusLine(0, 2, 0, static_cast<int>(full.size()) + 1) == full);

    // Characters, not bytes: a name in UTF-8 is cut between characters.
    auto named = RunningJobs();
    named.started("a", "\xC3\x89t\xC3\xA9 (AU)", "Plugin info", 0);

    // "[0/1] running 1 of " is 19 characters: 20 keep the whole "É".
    const auto cutName = named.statusLine(0, 1, 0, 24);
    auto characters = 0;

    for (const auto c: cutName)
        characters += (static_cast<unsigned char>(c) & 0xC0) == 0x80 ? 0 : 1;

    check(characters == 23, cutName);
    check(cutName == "[0/1] running 1 of \xC3\x89...", cutName);

    // A width too small for the ellipsis still draws what fits.
    check(jobs.statusLine(0, 2, 0, 3) == "[0", jobs.statusLine(0, 2, 0, 3));
};

auto tNotLive = test("StressorLiveStatus/aConsoleThatIsNotLiveOnlyKeepsTrack") = []
{
    // Not live, nothing is drawn: the jobs are kept all the same.
    auto console = LiveConsole(false);
    check(!console.isLive());

    console.jobStarted("a", "Gain (VST3)", "Plugin info");
    console.setProgress(0, 1);
    console.refresh();
    check(console.running().size() == 1);

    console.jobFinished("a");
    check(console.running().empty());
};

} // namespace StressorLiveStatusTests
