#pragma once

#include "ProcessContext.h"

namespace MakeASound
{

// Run by Engine over a device, or by a format adapter for a host.
class Processor
{
public:
    virtual ~Processor() = default;

    // Asked before prepare().
    virtual BusLayout getBusLayout() const { return BusLayout::stereoInOut(); }

    // Host thread, never concurrently with process(); again when the spec changes.
    virtual void prepare(const ProcessSpec& spec) = 0;

    // Audio thread. Must not allocate, lock or block.
    virtual void process(ProcessContext& context) noexcept = 0;

    // Audio thread, after a gap in the stream: drop state that spans blocks, keep
    // what prepare() built.
    virtual void reset() noexcept {}
};

} // namespace MakeASound
