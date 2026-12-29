#pragma once

#include <eacp/GPU/GPU.h>

#include <memory>

namespace MakeASound
{

// DSP::FFT's forward transform in compute shaders. Used on the device's thread only.
class GPUFFT
{
public:
    // Powers of two from 2^5 to 2^20.
    static bool isSupportedSize(int size) noexcept;

    // Allocates and compiles. The device must outlive it; after the device is restored
    // (GPUView::onDeviceRestored), make a new one.
    explicit GPUFFT(int sizeToUse,
                    eacp::GPU::Device& device = eacp::GPU::Device::shared());
    ~GPUFFT();

    // False with an unsupported size or an invalid device.
    bool isValid() const noexcept;

    // 0 with an unsupported size.
    int getSize() const noexcept;
    int getNumBins() const noexcept;

    // Records the transform of signal's first getSize() floats, submitting nothing.
    // Records nothing if it is shorter, or unless isValid().
    void encode(eacp::GPU::ComputePass& pass, const eacp::GPU::Buffer& signal);

    // getNumBins() floats each, from DC to Nyquist, unscaled. They hold the last encoded
    // transform for everything recorded after it.
    const eacp::GPU::Buffer& getReal() const noexcept;
    const eacp::GPU::Buffer& getImaginary() const noexcept;
    const eacp::GPU::Buffer& getMagnitudes() const noexcept;

private:
    struct Native;
    std::unique_ptr<Native> native;
};

} // namespace MakeASound
