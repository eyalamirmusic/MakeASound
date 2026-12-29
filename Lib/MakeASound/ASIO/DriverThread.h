#pragma once

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Utils/UniqueHandle-Windows.h>

#include "../Devices/DeviceInfo.h"

#include <functional>
#include <vector>

namespace MakeASound::ASIO
{

// A single-threaded COM apartment that pumps messages between pieces of work.
class DriverThread
{
public:
    using Work = std::function<void()>;

    DriverThread() = default;

    // Finishes the work already submitted. No run() may be made from here on.
    ~DriverThread();

    DriverThread(const DriverThread&) = delete;
    DriverThread& operator=(const DriverThread&) = delete;

    // From any thread, this one included: returns once `work`, which must not
    // throw, has run. The first call starts the thread; an error means it could not,
    // and that `work` did not run.
    Error run(const Work& work);

    bool isRunning() const;

private:
    struct Task
    {
        const Work& work;
        bool done = false;
    };

    Error startIfNeeded();
    void loop();
    bool runPending();

    mutable eacp::Threads::Mutex mutex;
    eacp::Threads::ConditionVariable taskDone;
    std::vector<Task*> pending;
    bool stopping = false;

    eacp::Windows::UniqueHandle wake;
    eacp::Threads::Thread thread;
};

} // namespace MakeASound::ASIO
