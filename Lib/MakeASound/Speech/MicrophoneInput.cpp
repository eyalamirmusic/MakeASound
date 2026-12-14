#include "MicrophoneInput.h"

#include <utility>

namespace MakeASound::Speech::Detail
{
MicrophoneInput::MicrophoneInput(AudioFeed::Sink sink)
    : feed(std::move(sink))
{
}

MicrophoneInput::~MicrophoneInput()
{
    stop();
}

std::optional<Error> MicrophoneInput::start(AudioSessionPolicy policy)
{
    previous = getSessionState();
    changedCategory = previous.available && !canRecord(previous.category);

    if (changedCategory && policy == AudioSessionPolicy::LeaveAlone)
    {
        changedCategory = false;
        return Error {ErrorCode::AudioSession,
                      "The audio session's category cannot record, and the policy "
                      "is LeaveAlone"};
    }

    auto session = makeRecordingSessionConfig(previous);
    devices.setSessionConfig(session);

    // On iOS the route has no input until the session can capture, so the default
    // input is read once it can; the stream's own open applies the same config
    // again.
    if (hasAudioSession())
    {
        appliedSession = true;

        if (auto error = applySessionConfig(session, {.wantsInput = true});
            error != MakeASound::Error::NoError)
        {
            restoreSession();
            return Error {ErrorCode::AudioSession,
                          "The audio session would not record: "
                              + getErrorMessage(error)};
        }
    }

    auto config = devices.getDefaultInputConfig();

    if (!config.input.has_value())
    {
        restoreSession();
        return Error {ErrorCode::AudioInput, "No microphone input is available"};
    }

    auto error = devices.start(config,
                               [this](AudioCallbackInfo& info)
                               { feed.push(info.getInput(), info.sampleRate); });

    if (error != MakeASound::Error::NoError)
    {
        devices.stop();
        restoreSession();
        return Error {ErrorCode::AudioInput,
                      "The microphone would not open: " + getErrorMessage(error)};
    }

    return std::nullopt;
}

void MicrophoneInput::stop()
{
    devices.stop();
    feed.flush();
    restoreSession();
}

// After this stream let go of the session: a session nothing else holds is
// deactivated, as the last stream's close does, and one another stream still runs
// in gets back the category this one changed.
void MicrophoneInput::restoreSession()
{
    if (!std::exchange(appliedSession, false))
        return;

    auto changed = std::exchange(changedCategory, false);

    if (getSessionHolders() == 0)
    {
        deactivateSession();
        return;
    }

    if (changed)
        applySessionConfig(makeSessionConfig(previous));
}
} // namespace MakeASound::Speech::Detail
