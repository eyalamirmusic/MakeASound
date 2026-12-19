#pragma once

#include "Mixer.h"
#include "../Devices/DeviceManager.h"
#include "../Devices/Engine.h"

namespace MakeASound::MSampler
{

// Message thread only, which is also the Mixer's control thread.
class Player
{
public:
    explicit Player(const MixerOptions& options = {});
    ~Player();

    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    Error start();

    // The device may settle on another rate.
    Error start(int preferredSampleRate);

    // The capture side is ignored. Restarts a running stream.
    Error start(const StreamConfig& config);

    void stop();
    bool isRunning() const;

    // Call from your own frame loop when no eacp event loop runs.
    bool poll();

    Mixer& getMixer() noexcept { return mixer; }
    const Mixer& getMixer() const noexcept { return mixer; }

    DeviceManager& getDevices() noexcept { return devices; }
    Engine& getEngine() noexcept { return engine; }

    static constexpr int pollIntervalMs = 100;

private:
    struct Poller;

    DeviceManager devices;
    Mixer mixer;
    Engine engine {devices};
    OwningPointer<Poller> poller;
};

} // namespace MakeASound::MSampler
