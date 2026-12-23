#pragma once

namespace MakeASound::Standalone
{

// Held by a thread of our own while it lists devices: its COM apartment on Windows.
class ScopedDeviceEnumeration
{
public:
    ScopedDeviceEnumeration() noexcept;
    ~ScopedDeviceEnumeration();

    ScopedDeviceEnumeration(const ScopedDeviceEnumeration&) = delete;
    ScopedDeviceEnumeration& operator=(const ScopedDeviceEnumeration&) = delete;

private:
    [[maybe_unused]] bool ownsApartment = false;
};

} // namespace MakeASound::Standalone
