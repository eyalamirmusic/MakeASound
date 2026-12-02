#include "Player.h"

#include <eacp/Core/Threads/Timer.h>

namespace MakeASound::MSampler
{

// The message-thread timer behind the automatic poll(), kept out of the header so
// no eacp type reaches it.
struct Player::Poller
{
    explicit Poller(Player& player)
        : timer([&player] { player.poll(); }, eacp::Time::MS {pollIntervalMs})
    {
    }

    eacp::Threads::Timer timer;
};

Player::Player(const MixerOptions& options)
    : mixer(options)
    , poller(EA::makeOwned<Poller>(*this))
{
}

Player::~Player()
{
    poller.reset();
    stop();
}

Error Player::start()
{
    return start(devices.getDefaultOutputConfig());
}

Error Player::start(int preferredSampleRate)
{
    auto config = devices.getDefaultOutputConfig();

    if (preferredSampleRate > 0)
        config.sampleRate = preferredSampleRate;

    return start(config);
}

Error Player::start(const StreamConfig& config)
{
    auto outputOnly = config;
    outputOnly.input.reset();

    return engine.start(outputOnly, mixer);
}

void Player::stop()
{
    engine.stop();
}

bool Player::isRunning() const
{
    return engine.isRunning();
}

bool Player::poll()
{
    if (!engine.takeRestartRequest())
        return false;

    engine.restart();
    return true;
}

} // namespace MakeASound::MSampler
