#pragma once

#include <eacp/Core/Utils/Common.h>

#include <atomic>
#include <memory>

namespace MakeASound::Convolution
{

// Runs one callback on the message thread, always from its loop, and not once the
// notifier is destroyed. The callback may destroy it.
class ChangeNotifier
{
public:
    explicit ChangeNotifier(const eacp::Callback& callbackToUse);

    // Any thread but the audio one, one at a time. Joins a call not yet started.
    void post() noexcept;

private:
    struct Call
    {
        void run();

        std::weak_ptr<const eacp::Callback> callback;
        std::atomic<bool> hasStarted {false};
    };

    std::shared_ptr<const eacp::Callback> callback;
    std::weak_ptr<Call> lastCall;
};

} // namespace MakeASound::Convolution
