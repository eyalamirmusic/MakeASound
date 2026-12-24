#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <utility>

namespace MakeASound::Tests
{

// Runs work on its own thread, so that a deadlock fails a case instead of blocking
// the suite. Work that overruns is left behind: it must own everything it touches.
template <typename Work>
bool finishesWithin(std::chrono::milliseconds limit, Work work)
{
    auto finished = std::make_shared<std::atomic<bool>>(false);

    auto worker = std::thread(
        [finished, work = std::move(work)]
        {
            work();
            *finished = true;
        });

    auto deadline = std::chrono::steady_clock::now() + limit;

    while (!*finished && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));

    if (!*finished)
    {
        worker.detach();
        return false;
    }

    worker.join();
    return true;
}

} // namespace MakeASound::Tests
