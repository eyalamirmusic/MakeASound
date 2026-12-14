#include "SpeechPlatform.h"

// Where there is no recognizer: Windows, Linux, Android and the web. Every query
// says so, and every session finishes at once with ErrorCode::Unsupported, through
// the same callbacks as anywhere else.

namespace MakeASound::Speech
{
bool isSupported(AudioInput)
{
    return false;
}

bool isAvailable(const std::string&, bool)
{
    return false;
}

Vector<std::string> getSupportedLocales()
{
    return {};
}

Authorization getAuthorizationStatus(AudioInput)
{
    return Authorization::Unsupported;
}

void Detail::requestAuthorizationNative(AudioInput, AuthorizationCallback onResult)
{
    onResult(Authorization::Unsupported);
}

Detail::SessionFactory Detail::getNativeSessions()
{
    return [](const RecognitionOptions&, SessionEvents events)
    {
        events.finished(
            Error {ErrorCode::Unsupported, "No speech recognizer on this platform"});
        return OwningPointer<Session> {};
    };
}
} // namespace MakeASound::Speech
