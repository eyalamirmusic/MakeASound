#include "DriverThread.h"

#include <objbase.h>

#include <utility>

namespace MakeASound::ASIO
{
namespace
{
using eacp::Threads::ScopedLock;

class ScopedApartment
{
public:
    ScopedApartment() noexcept
        : entered(SUCCEEDED(CoInitializeEx(
              nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
    {
    }

    ~ScopedApartment()
    {
        if (entered)
            CoUninitialize();
    }

    ScopedApartment(const ScopedApartment&) = delete;
    ScopedApartment& operator=(const ScopedApartment&) = delete;

private:
    bool entered = false;
};

void dispatchMessages() noexcept
{
    auto message = MSG {};

    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

void waitForMessageOr(HANDLE event) noexcept
{
    MsgWaitForMultipleObjectsEx(
        1, &event, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
}
} // namespace

DriverThread::~DriverThread()
{
    if (!isRunning())
        return;

    {
        auto lock = ScopedLock {mutex};
        stopping = true;
    }

    SetEvent(wake.get());
    thread.join();
}

Error DriverThread::run(const Work& work)
{
    auto lock = ScopedLock {mutex};

    if (auto error = startIfNeeded(); error != Error::NoError)
        return error;

    if (thread.isCurrentThread())
    {
        lock.unlock();
        work();
        return Error::NoError;
    }

    auto task = Task {.work = work};
    pending.push_back(&task);
    SetEvent(wake.get());

    taskDone.wait(lock, [&] { return task.done; });
    return Error::NoError;
}

bool DriverThread::isRunning() const
{
    auto lock = ScopedLock {mutex};
    return thread.isJoinable();
}

Error DriverThread::startIfNeeded()
{
    if (thread.isJoinable())
        return Error::NoError;

    wake.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));

    if (!wake)
        return Error::SYSTEM_ERROR;

    try
    {
        thread.setOptions({.name = "MakeASound ASIO driver"});
        thread.start([this] { loop(); });
    }
    catch (...)
    {
        return Error::THREAD_ERROR;
    }

    return Error::NoError;
}

void DriverThread::loop()
{
    auto apartment = ScopedApartment {};

    while (runPending())
    {
        waitForMessageOr(wake.get());
        dispatchMessages();
    }
}

bool DriverThread::runPending()
{
    auto lock = ScopedLock {mutex};

    while (!pending.empty())
    {
        auto tasks = std::exchange(pending, {});

        for (auto* task: tasks)
        {
            lock.unlock();
            task->work();
            lock.lock();

            task->done = true;
            taskDone.notifyAll();
        }
    }

    return !stopping;
}

} // namespace MakeASound::ASIO
