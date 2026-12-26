#include "ChangeNotifier.h"

#include <eacp/Core/Threads/EventLoop.h>

namespace MakeASound::Convolution
{

ChangeNotifier::ChangeNotifier(const eacp::Callback& callbackToUse)
{
    if (callbackToUse)
        callback = std::make_shared<const eacp::Callback>(callbackToUse);
}

void ChangeNotifier::post() noexcept
{
    if (callback == nullptr)
        return;

    if (auto waiting = lastCall.lock(); waiting != nullptr && !waiting->hasStarted)
        return;

    try
    {
        auto call = std::make_shared<Call>();
        call->callback = callback;
        eacp::Threads::callAsync([call] { call->run(); });
        lastCall = call;
    }
    catch (...)
    {
    }
}

void ChangeNotifier::Call::run()
{
    hasStarted = true;

    if (auto strong = callback.lock())
        (*strong)();
}

} // namespace MakeASound::Convolution
