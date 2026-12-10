#include "AudioSession.h"

#include <emscripten/em_js.h>

// A browser opens an AudioContext suspended until the page has had a gesture,
// and miniaudio resumes its streams on the first click or touch only, once.
// This resumes every started stream still suspended on any press or key, for
// as long as the page lives, so a key on the typing keyboard starts the sound
// as a click does, and a stream opened later is covered too.
EM_JS(void, makeasound_resume_on_gesture, (), {
    if (typeof document == 'undefined' || globalThis.makeAsoundResumesOnGesture)
        return;

    globalThis.makeAsoundResumesOnGesture = true;

    var resume = function () {
        var miniaudio = globalThis.miniaudio;

        if (!miniaudio)
            return;

        miniaudio.devices.forEach(function (device) {
            if (device && device.webaudio
                && device.state === miniaudio.device_state.started
                && device.webaudio.state === 'suspended')
                device.webaudio.resume();
        });
    };

    ['pointerdown', 'pointerup', 'keydown', 'touchend', 'click'].forEach(
        function (type) { document.addEventListener(type, resume, true); });
});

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
