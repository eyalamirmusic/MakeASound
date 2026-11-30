#include "AudioSession.h"

#include <eacp/Core/Android/Jni.h>
#include <eacp/Core/Android/Permissions-Android.h>
#include <eacp/Core/Threads/EventLoop.h>

namespace MakeASound
{
namespace
{
constexpr auto recordAudio = "android.permission.RECORD_AUDIO";

// On the main thread, where an Activity expects to be asked from. The answer needs
// no handling here: recovery keeps retrying the refused open, and the retry after
// a grant opens the stream. eacp folds a request made while the prompt is up into
// the one showing, and once the user picks "don't ask again" Android refuses
// without showing anything, so asking on every open the host makes is safe.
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

    // No JVM to ask (a process that never handed eacp one): AAudio's own open
    // decides instead.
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
