#pragma once

#include "Mixer.h"
#include "../Devices/DeviceManager.h"
#include "../Devices/Engine.h"

namespace MakeASound::MSampler
{

// A Mixer playing on the default output device, for a game that wants sound in
// two lines:
//
//     auto player = MSampler::Player();
//     player.start();
//     player.getMixer().play(jumpSound);
//
// It owns a DeviceManager, an Engine with no MIDI (so no MIDI client is ever
// created) and the Mixer, and leaves to the Engine what a hand-rolled device
// callback has to get right: the Mixer is prepared before the stream opens (an
// unprepared one renders silence), prepared again for the rate and block size
// the device actually settled on, and the stream stops before the Mixer goes.
//
// Rate changes while running: a device that comes back at another rate or block
// size (the OS changed it, or DeviceManager's auto-recovery re-opened it) plays
// silence and asks for a restart, which poll() grants: it stops the stream,
// re-prepares the Mixer for the new shape and opens it again. Music and voices
// carry on across it. A message-thread timer calls poll() a few times a second,
// so an app running eacp's event loop needs nothing more; one that runs no eacp
// loop calls poll() itself, from its own frame loop.
//
// Threads: every member is for the message thread, the one that loads samples
// and drives the Mixer's control side (Mixer.h: exactly one control thread).
// DeviceManager's notifications are left for the app (getDevices()); the Player
// drains none of them.
//
// Built only with the device library (MAKEASOUND_BUILD_DEVICES), as its own
// target, MakeASound::MSamplerPlayer; MSampler itself stays device-free.
class Player
{
public:
    explicit Player(const MixerOptions& options = {});
    ~Player();

    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // The default output device at its own rate, NO_DEVICES_FOUND where there is
    // none.
    Error start();

    // The default output device, asking it for this rate. The device may run
    // another one, which the Mixer is then prepared for.
    Error start(int preferredSampleRate);

    // Any config; its capture side is dropped, since the Mixer only plays. An
    // unset block size opens at Engine::defaultBlockSize. Restarts a running
    // stream. A failure leaves no stream running and the Player usable.
    Error start(const StreamConfig& config);

    void stop();
    bool isRunning() const;

    // Grants a pending restart request (see above): true when it restarted the
    // stream, whether or not the device then came up. Cheap when there is none.
    bool poll();

    Mixer& getMixer() noexcept { return mixer; }
    const Mixer& getMixer() const noexcept { return mixer; }

    // For device selection, notifications and what the stream runs.
    DeviceManager& getDevices() noexcept { return devices; }
    Engine& getEngine() noexcept { return engine; }

    // How often the timer calls poll().
    static constexpr int pollIntervalMs = 100;

private:
    struct Poller;

    // In this order, so the stream stops (the Engine's destructor) before the
    // Mixer it renders is destroyed, and the poller goes first of all.
    DeviceManager devices;
    Mixer mixer;
    Engine engine {devices};
    OwningPointer<Poller> poller;
};

} // namespace MakeASound::MSampler
