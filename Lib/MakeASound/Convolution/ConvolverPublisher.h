#pragma once

#include "../DSP/MultiChannelConvolver.h"

#include <ea_data_structures/Structures/SharedGUIData.h>

#include <memory>

namespace MakeASound::Convolution
{

// From makeMessageThreadPtr(), so that the audio thread never frees one. Null is
// silence.
using ConvolverPtr = std::shared_ptr<DSP::MultiChannelConvolver>;

// Hands convolvers to the audio thread. Everything but pull() needs a lock around it
// that the audio thread never takes.
class ConvolverPublisher
{
public:
    ConvolverPublisher() noexcept;

    // Keeps the convolver for retry() when there is no room for it.
    void publish(ConvolverPtr convolver);
    bool hasUndelivered() const noexcept { return undelivered; }
    void retry();

    // Never while pull() may run: replaces all that was published.
    void replaceAll(ConvolverPtr convolver);

    const ConvolverPtr& getNewest() const noexcept { return newest; }

    // Audio thread. The reference is valid until the next pull().
    const ConvolverPtr& pull() noexcept { return exchange.getRealTime(); }

private:
    static constexpr int numSlots = 4;

    ConvolverPtr newest;
    bool undelivered = false;
    EA::GUIToRealTime<ConvolverPtr, numSlots> exchange;
};

} // namespace MakeASound::Convolution
