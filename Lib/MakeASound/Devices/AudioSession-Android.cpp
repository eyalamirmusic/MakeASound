#include "AudioSession.h"

#include <eacp/Core/Android/Jni.h>
#include <eacp/Core/Android/Permissions-Android.h>
#include <eacp/Core/Threads/EventLoop.h>

namespace MakeASound
{
namespace
{
constexpr auto recordAudio = "android.permission.RECORD_AUDIO";

// Main thread. Safe to call on every open: see README.md.
void askForMicrophone()
{
    eacp::Threads::callAsync(
        [] { eacp::Android::requestPermission(recordAudio, [](bool) {}); });
}
} // namespace

bool hasAudioSession()
{
    return false;
}

Error applySessionConfig(const SessionConfig&, const SessionRequest& request)
{
    if (!request.wantsInput)
        return Error::NoError;

    if (eacp::Jni::currentEnv() == nullptr)
        return Error::NoError;

    if (eacp::Android::hasPermission(recordAudio))
        return Error::NoError;

    if (request.mayAskUser)
        askForMicrophone();

    return Error::PERMISSION_DENIED;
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
