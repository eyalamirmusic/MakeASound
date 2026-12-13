#include "AudioSession.h"

// Devices-Web.js: resumes every started stream the browser holds suspended or
// interrupted on any press or key on the page, and when the page shows again.
extern "C" void makeasound_resume_on_gesture();

// Devices-Web.js: navigator.audioSession.type, where the browser has the Audio
// Session API (Safari 17 and later); nothing elsewhere.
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

// Left on "auto", Safari plays Web Audio as ambient sound, which the ring switch
// silences: "playback" keeps Playback audible with the switch on silent, as
// AVAudioSessionCategoryPlayback does on iOS. The options have no counterpart;
// the browser decides whether other audio keeps playing.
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
