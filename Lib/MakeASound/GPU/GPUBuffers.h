#pragma once

#include <eacp/GPU/GPU.h>

#include <cstdint>
#include <span>
#include <vector>

namespace MakeASound::Detail
{

inline std::int64_t getFloatBytes(int numFloats) noexcept
{
    return static_cast<std::int64_t>(numFloats)
           * static_cast<std::int64_t>(sizeof(float));
}

inline eacp::GPU::Buffer makeFloatBuffer(eacp::GPU::Device& device,
                                         const std::vector<float>& values)
{
    return device.makeBuffer(std::span<const float> {values},
                             eacp::GPU::BufferUsage::Storage);
}

template <typename Kernel>
void dispatchInOrder(eacp::GPU::ComputePass& pass, Kernel& kernel, int numThreads)
{
    pass.dispatch(kernel, numThreads);
    pass.barrier();
}

} // namespace MakeASound::Detail
