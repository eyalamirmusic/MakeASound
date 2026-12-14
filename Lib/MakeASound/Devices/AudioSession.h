#pragma once

#include <Miro/Miro.h>

#include "DeviceInfo.h"

#include <optional>

namespace MakeASound
{

// What the platform's audio session lets an app be. Only iOS has one; everywhere
// else hasAudioSession() is false and the calls below do nothing, but for the
// web's applySessionConfig, which lets the page's gestures resume a stream the
// browser opened suspended.
enum class SessionCategory
{
    // Output only, still audible with the ring switch silent. No microphone, so no
    // usage description and no recording indicator.
    Playback,

    Record,

    // The only category that can capture, and the reason a duplex app needs
    // NSMicrophoneUsageDescription.
    PlayAndRecord,

    // Output only, mixed with whatever else is playing and silenced by the switch.
    Ambient
};

// What the session tunes the route for, on top of the category. VoiceChat is what
// voice processing wants (PlayAndRecord only); the others are listed for apps that
// set one themselves.
enum class SessionMode
{
    Default,
    VoiceChat,
    VideoChat,
    SpokenAudio,
    Measurement
};

struct SessionOptions
{
    // Leave other apps playing. Off, opening a stream stops the user's music.
    bool mixWithOthers = false;
    bool duckOthers = false;

    // PlayAndRecord routes to the receiver unless this is set, which sounds like a
    // broken phone.
    bool defaultToSpeaker = true;

    // For PlayAndRecord (and a Bluetooth microphone in Record). Playback and Ambient
    // always route to Bluetooth speakers and AirPlay, and cannot be asked to.
    bool allowBluetooth = true;
    bool allowAirPlay = true;

    MIRO_REFLECT(
        mixWithOthers, duckOthers, defaultToSpeaker, allowBluetooth, allowAirPlay)
};

struct SessionConfig
{
    // Unset follows the stream: Playback with no input side, PlayAndRecord with one.
    std::optional<SessionCategory> category;

    SessionOptions options;

    // Unset leaves the session's mode alone. A voice-processing stream sets
    // VoiceChat unless this names another mode (see makeVoiceSessionConfig), and
    // the session keeps it afterwards: an app that moves from a voice stream to an
    // ordinary one and wants the Default mode back sets it here.
    std::optional<SessionMode> mode;

    // What to ask the route for. 0 follows the stream — the rate and block size the
    // StreamConfig asked for. The route grants what it can either way, and
    // getSessionState() says what that was.
    int preferredSampleRate = 0;
    int preferredBlockSize = 0;

    MIRO_REFLECT(category, options, mode, preferredSampleRate, preferredBlockSize)
};

// What the session is doing now, as opposed to what was asked of it.
struct SessionState
{
    bool available = false;

    SessionCategory category = SessionCategory::Playback;
    SessionOptions options;
    SessionMode mode = SessionMode::Default;

    int outputChannels = 0;
    int inputChannels = 0;
    int sampleRate = 0;
    int blockSize = 0;

    // The route's own latency, on top of whatever the stream reports.
    double outputLatencySeconds = 0.0;
    double inputLatencySeconds = 0.0;

    MIRO_REFLECT(available,
                 category,
                 options,
                 mode,
                 outputChannels,
                 inputChannels,
                 sampleRate,
                 blockSize,
                 outputLatencySeconds,
                 inputLatencySeconds)
};

// What the stream opening the session needs from it.
struct SessionRequest
{
    // Resolves an unset category: PlayAndRecord with an input, Playback without.
    bool wantsInput = false;

    // Puts the system's microphone prompt up for an input the user has not allowed
    // (Android). A host's own open asks, recovery's retries never do: they would
    // put the prompt back every interval after the user declined it.
    bool mayAskUser = false;
};

bool hasAudioSession();

// What of `options` the category takes. iOS fails setCategory outright, with the
// stream never opening, for an option the category cannot carry.
SessionOptions getOptionsForCategory(const SessionOptions& options,
                                     SessionCategory category);

// Whether a session in `category` can capture: Record and PlayAndRecord.
bool canRecord(SessionCategory category) noexcept;

// The config that puts the session back as `state` found it: its category,
// options and mode, and its rate and block size as the preferences.
SessionConfig makeSessionConfig(const SessionState& state);

// The session a stream that records beside the app's own streams opens with
// (Speech's microphone, say), from what the session is doing now: `current` as it
// is where its category can already record; otherwise PlayAndRecord with its
// options and defaultToSpeaker, so its playback stays on the speaker, and its mode
// unless PlayAndRecord cannot take it (SpokenAudio, which falls back to Default).
// Its rate and block size stay the preferences either way, so the route does not
// move under a stream that is already running. An unavailable session (every
// platform but iOS) gives an empty config, which follows the stream.
SessionConfig makeRecordingSessionConfig(const SessionState& current);

// Applies the config and activates. NoError where there is no session to apply it
// to. PERMISSION_DENIED for an input the user has not allowed (Android).
Error applySessionConfig(const SessionConfig& config,
                         const SessionRequest& request = {});

// Deactivates whatever holds it. A stream closing calls releaseSession instead.
Error deactivateSession();

// Every open stream holds the session, from a successful open to its close, and
// only the last one to let go deactivates it: an app may run more than one
// DeviceManager on the one session (its own and Speech's microphone, say), and
// closing one must not stop the others. The stream backends call these, one
// release for each hold; an app has no need to. Releasing with nothing held
// deactivates and leaves the count at zero.
void holdSession() noexcept;
Error releaseSession();

// How many streams hold the session now.
int getSessionHolders() noexcept;

SessionState getSessionState();

} // namespace MakeASound
