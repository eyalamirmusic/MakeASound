#pragma once

#include "ASIO-Backend.h"

namespace MakeASound::ASIO
{

// Every PCM and float type; the DSD ones are not.
bool isSupported(ASIOSampleType type) noexcept;

// 0 when unsupported.
int getBytesPerSample(ASIOSampleType type) noexcept;

// One channel's samples, at any alignment; the buffers must not overlap. An
// unsupported type reads as silence.
void toFloat(ASIOSampleType type,
             const void* source,
             float* dest,
             int numSamples) noexcept;

// Integers clamp to full scale, and a NaN becomes silence; floats are copied as
// they are. An unsupported type leaves dest untouched.
void fromFloat(ASIOSampleType type,
               const float* source,
               void* dest,
               int numSamples) noexcept;

} // namespace MakeASound::ASIO
