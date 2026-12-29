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

    if (auto error = makeRouteCaptureReady(session))
        return error;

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

std::optional<Error>
    MicrophoneInput::makeRouteCaptureReady(const SessionConfig& session)
{
    if (!hasAudioSession())
        return std::nullopt;

    appliedSession = true;
    auto error = applySessionConfig(session, {.wantsInput = true});

    if (error == MakeASound::Error::NoError)
        return std::nullopt;

    restoreSession();
    return Error {ErrorCode::AudioSession,
                  "The audio session would not record: " + getErrorMessage(error)};
}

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
