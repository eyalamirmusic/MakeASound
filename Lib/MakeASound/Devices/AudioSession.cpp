#include "AudioSession.h"

#include <atomic>

namespace MakeASound
{
namespace
{
std::atomic<int> sessionHolders {0};
} // namespace

bool canRecord(SessionCategory category) noexcept
{
    return category == SessionCategory::Record
           || category == SessionCategory::PlayAndRecord;
}

SessionConfig makeSessionConfig(const SessionState& state)
{
    auto config = SessionConfig {};
    config.category = state.category;
    config.options = state.options;
    config.mode = state.mode;
    config.preferredSampleRate = state.sampleRate;
    config.preferredBlockSize = state.blockSize;

    return config;
}

SessionConfig makeRecordingSessionConfig(const SessionState& current)
{
    if (!current.available)
        return {};

    auto config = makeSessionConfig(current);

    if (canRecord(current.category))
        return config;

    config.category = SessionCategory::PlayAndRecord;
    config.options.defaultToSpeaker = true;

    // A spoken-audio app (a podcast player, say) is a Playback one: PlayAndRecord
    // refuses the mode, and the whole setCategory with it.
    if (config.mode == SessionMode::SpokenAudio)
        config.mode = SessionMode::Default;

    return config;
}

void holdSession() noexcept
{
    sessionHolders.fetch_add(1);
}

Error releaseSession()
{
    auto held = sessionHolders.load();

    while (held > 0 && !sessionHolders.compare_exchange_weak(held, held - 1))
    {
    }

    if (held > 1)
        return Error::NoError;

    return deactivateSession();
}

int getSessionHolders() noexcept
{
    return sessionHolders.load();
}

SessionOptions getOptionsForCategory(const SessionOptions& options,
                                     SessionCategory category)
{
    // AVAudioSessionTypes.h, option by option. Output-only categories already route
    // to Bluetooth A2DP and AirPlay and cannot be told so; Bluetooth HFP is a
    // microphone, so Record keeps it. Ambient always mixes, and ducking from it is
    // refused.
    auto mixes = category == SessionCategory::Playback
                 || category == SessionCategory::PlayAndRecord;

    auto taken = options;
    taken.mixWithOthers = options.mixWithOthers && mixes;
    taken.duckOthers = options.duckOthers && mixes;
    taken.defaultToSpeaker =
        options.defaultToSpeaker && category == SessionCategory::PlayAndRecord;
    taken.allowBluetooth = options.allowBluetooth
                           && (category == SessionCategory::PlayAndRecord
                               || category == SessionCategory::Record);
    taken.allowAirPlay =
        options.allowAirPlay && category == SessionCategory::PlayAndRecord;

    return taken;
}

} // namespace MakeASound
