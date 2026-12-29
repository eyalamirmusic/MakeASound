#pragma once

#include <MakeASound/Common/Common.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The command line's view of what is running now. Tests run in several worker
// processes at once, so more than one is in flight: on a terminal they share one
// status line under the results ("[12/40] running 3 of Gain (VST3): Plugin
// info 4s, ..."), redrawn in place with a carriage return (no ANSI escapes, so
// a Windows console draws it too); elsewhere (a pipe, a file, CI) each job that
// starts is a plain line of its own, printed by the caller.
namespace MakeASound::Stressor
{

// The jobs in flight, oldest first, so one that hangs stays at the front.
class RunningJobs
{
public:
    // `key` names the job (its plugin, test and repeat); `plugin` and `test`
    // are what the status line shows of it. A key already running restarts
    // its clock.
    void started(std::string key,
                 std::string plugin,
                 std::string test,
                 std::int64_t nowMs);

    // A key not running is ignored.
    void finished(std::string_view key);

    int size() const noexcept;
    bool empty() const noexcept;

    // "[12/40] running 2 of A: Plugin info 4s, Bus layout 0s" while every job
    // is of one plugin, "[12/40] running 2: A: Plugin info 4s, B: Bus layout
    // 0s" otherwise; at most `columns` - 1 characters (UTF-8 code points), cut
    // with "..." where the jobs do not fit. Empty when nothing runs.
    std::string
        statusLine(int done, int total, std::int64_t nowMs, int columns) const;

private:
    struct Job
    {
        std::string key;
        std::string plugin;
        std::string test;
        std::int64_t startedMs = 0;
    };

    Vector<Job> jobs;
};

// The columns of the terminal stdout writes to, or nullopt when stdout is not
// a terminal (a pipe, a file). Per platform: LiveStatus-Default.cpp (isatty
// and TIOCGWINSZ), LiveStatus-Windows.cpp (the console's screen buffer).
std::optional<int> terminalColumns();

// Whether the command line should draw the status line: stdout is a terminal,
// and the environment does not say otherwise (CI set, TERM=dumb).
bool wantsLiveStatus();

// stdout, with RunningJobs' status line kept under what is printed when live;
// when not live, print() is Console::print and nothing else is ever written.
class LiveConsole
{
public:
    explicit LiveConsole(bool live);
    ~LiveConsole();

    LiveConsole(const LiveConsole&) = delete;
    LiveConsole& operator=(const LiveConsole&) = delete;

    bool isLive() const noexcept;

    // A job in flight from now (RunningJobs::started), drawn at once.
    void jobStarted(std::string key, std::string plugin, std::string test);

    // A job done, and the progress the status line shows: drawn by the next
    // print() or refresh().
    void jobFinished(std::string_view key);
    void setProgress(int done, int total) noexcept;

    const RunningJobs& running() const noexcept;

    // A line above the status line: the status line is wiped, the line
    // printed, and the status line drawn again under it.
    void print(std::string_view line);

    // Redraws the status line if its text changed (its clocks tick once a
    // second).
    void refresh();

    // Wipes the status line, for output that does not go through print().
    void clear();

private:
    void write(std::string_view text);

    bool live = false;
    RunningJobs jobs;
    int done = 0;
    int total = 0;
    std::string shown;
};

} // namespace MakeASound::Stressor
