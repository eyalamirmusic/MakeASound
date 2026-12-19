#include "AudioSession.h"

// Devices-Web.js.
extern "C" void makeasound_resume_on_gesture();

// Devices-Web.js: navigator.audioSession.type (Safari 17+).
extern "C" void makeasound_set_web_audio_session_type(const char* type);

namespace MakeASound
{
namespace
{
SessionCategory resolveSessionCategory(const SessionConfig& config,
                                       const SessionRequest& request)
{
    if (config.category)
        return *config.category;

    return request.wantsInput ? SessionCategory::PlayAndRecord
                              : SessionCategory::Playback;
}

const char* getWebAudioSessionType(SessionCategory category)
{
    switch (category)
    {
        case SessionCategory::Ambient:
            return "ambient";
        case SessionCategory::Record:
        case SessionCategory::PlayAndRecord:
            return "play-and-record";
        case SessionCategory::Playback:
            break;
    }

    return "playback";
}
} // namespace

bool hasAudioSession()
{
    return false;
}

Error applySessionConfig(const SessionConfig& config, const SessionRequest& request)
{
    makeasound_set_web_audio_session_type(
        getWebAudioSessionType(resolveSessionCategory(config, request)));
    makeasound_resume_on_gesture();
    return Error::NoError;
}

Error deactivateSession()
{
    return Error::NoError;
}

SessionState getSessionState()
{
    return {};
}

} // namespace MakeASound
