#include "AudioSession.h"

// Devices-Web.js: resumes every started stream the browser holds suspended on
// any press or key on the page.
extern "C" void makeasound_resume_on_gesture();

namespace MakeASound
{

bool hasAudioSession()
{
    return false;
}

Error applySessionConfig(const SessionConfig&, const SessionRequest&)
{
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
