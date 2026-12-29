#include "ConvolverPublisher.h"

#include <utility>

namespace MakeASound::Convolution
{

ConvolverPublisher::ConvolverPublisher() noexcept
{
    exchange.blockStarted();
}

void ConvolverPublisher::publish(ConvolverPtr convolver)
{
    if (convolver == newest)
        return;

    newest = std::move(convolver);
    undelivered = !exchange.tryPush(newest);
}

void ConvolverPublisher::retry()
{
    if (undelivered)
        undelivered = !exchange.tryPush(newest);
}

void ConvolverPublisher::replaceAll(ConvolverPtr convolver)
{
    newest = std::move(convolver);
    undelivered = false;
    exchange.fill(newest);
    exchange.blockStarted();
}

} // namespace MakeASound::Convolution
