#include "LiveStatus.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Environment.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace MakeASound::Stressor
{

// Named, not anonymous: a unity batch is one TU.
namespace LiveStatusHelpers
{
bool isContinuationByte(char c) noexcept
{
    return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

int codePoints(std::string_view text) noexcept
{
    auto count = 0;

    for (const auto c: text)
        count += isContinuationByte(c) ? 0 : 1;

    return count;
}

// The first `limit` code points of `text`.
std::string firstCodePoints(std::string_view text, int limit)
{
    auto count = 0;
    auto end = std::size_t(0);

    for (; end < text.size(); ++end)
    {
        if (!isContinuationByte(text[end]))
        {
            if (count == limit)
                break;

            ++count;
        }
    }

    return std::string(text.substr(0, end));
}

std::int64_t steadyNowMs()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}
} // namespace LiveStatusHelpers

// RunningJobs

void RunningJobs::started(std::string key,
                          std::string plugin,
                          std::string test,
                          std::int64_t nowMs)
{
    finished(key);
    jobs.add(Job {.key = std::move(key),
                  .plugin = std::move(plugin),
                  .test = std::move(test),
                  .startedMs = nowMs});
}

void RunningJobs::finished(std::string_view key)
{
    jobs.removeIndexesMatching([&](const Job& job) { return job.key == key; });
}

int RunningJobs::size() const noexcept
{
    return jobs.size();
}

bool RunningJobs::empty() const noexcept
{
    return jobs.empty();
}

std::string RunningJobs::statusLine(int done,
                                    int total,
                                    std::int64_t nowMs,
                                    int columns) const
{
    if (jobs.empty())
        return {};

    // One plugin's jobs name it once, up front.
    auto onePlugin = true;

    for (const auto& job: jobs)
        onePlugin = onePlugin && job.plugin == jobs[0].plugin;

    auto text = "[" + std::to_string(done) + "/" + std::to_string(total)
                + "] running " + std::to_string(jobs.size());
    text += onePlugin ? " of " + jobs[0].plugin + ": " : std::string(": ");

    for (auto i = 0; i < jobs.size(); ++i)
    {
        const auto& job = jobs[i];
        const auto elapsedMs = std::max<std::int64_t>(0, nowMs - job.startedMs);

        if (i > 0)
            text += ", ";

        if (!onePlugin)
            text += job.plugin + ": ";

        text += job.test + " " + std::to_string(elapsedMs / 1000) + "s";
    }

    // One column short of the width, so the cursor never wraps to a new row.
    const auto limit = std::max(1, columns - 1);

    if (LiveStatusHelpers::codePoints(text) <= limit)
        return text;

    const auto ellipsis = std::string_view("...");
    const auto room = limit - static_cast<int>(ellipsis.size());

    if (room <= 0)
        return LiveStatusHelpers::firstCodePoints(text, limit);

    return LiveStatusHelpers::firstCodePoints(text, room) + std::string(ellipsis);
}

bool wantsLiveStatus()
{
    if (eacp::getEnvFlag("CI") || eacp::getEnvValue("TERM") == "dumb")
        return false;

    return terminalColumns().has_value();
}

// LiveConsole

LiveConsole::LiveConsole(bool liveToUse)
    : live(liveToUse)
{
}

LiveConsole::~LiveConsole()
{
    clear();
}

bool LiveConsole::isLive() const noexcept
{
    return live;
}

void LiveConsole::jobStarted(std::string key, std::string plugin, std::string test)
{
    jobs.started(std::move(key),
                 std::move(plugin),
                 std::move(test),
                 LiveStatusHelpers::steadyNowMs());
    refresh();
}

void LiveConsole::jobFinished(std::string_view key)
{
    jobs.finished(key);
}

void LiveConsole::setProgress(int doneToUse, int totalToUse) noexcept
{
    done = doneToUse;
    total = totalToUse;
}

const RunningJobs& LiveConsole::running() const noexcept
{
    return jobs;
}

void LiveConsole::print(std::string_view line)
{
    if (!live)
    {
        eacp::Console::print(line);
        return;
    }

    clear();
    eacp::Console::print(line);
    refresh();
}

void LiveConsole::clear()
{
    if (!live || shown.empty())
        return;

    const auto width = LiveStatusHelpers::codePoints(shown);
    write("\r" + std::string(static_cast<std::size_t>(width), ' ') + "\r");
    shown.clear();
}

void LiveConsole::refresh()
{
    if (!live)
        return;

    const auto columns = terminalColumns().value_or(80);
    const auto now = LiveStatusHelpers::steadyNowMs();
    const auto text = jobs.statusLine(done, total, now, columns);

    if (text == shown)
        return;

    // A shorter line is padded over what was there, then written again so the
    // cursor ends after it.
    const auto before = LiveStatusHelpers::codePoints(shown);
    const auto after = LiveStatusHelpers::codePoints(text);

    if (after < before)
        write("\r" + std::string(static_cast<std::size_t>(before), ' ') + "\r"
              + text);
    else
        write("\r" + text);

    shown = text;
}

void LiveConsole::write(std::string_view text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

} // namespace MakeASound::Stressor
