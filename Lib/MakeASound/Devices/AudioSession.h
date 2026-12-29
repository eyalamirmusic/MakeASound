#pragma once

#include <Miro/Miro.h>

#include "DeviceInfo.h"

#include <optional>

namespace MakeASound
{

// Only iOS has a session; elsewhere these do nothing (the web: see README.md).
enum class SessionCategory
{
    // Output only, audible with the ring switch silent.
    Playback,

    Record,

    // Needs NSMicrophoneUsageDescription.
    PlayAndRecord,

    // Output only, mixed with whatever else is playing and silenced by the switch.
    Ambient
};

// Voice processing uses VoiceChat (PlayAndRecord only).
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

    // Without it, PlayAndRecord plays through the receiver.
    bool defaultToSpeaker = true;

    // For PlayAndRecord, and a Bluetooth microphone in Record.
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

    // Unset leaves the mode alone, including the VoiceChat a voice stream left.
    std::optional<SessionMode> mode;

    // 0 follows the stream. getSessionState() reports what the route granted.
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

struct SessionRequest
{
    // Resolves an unset category: PlayAndRecord with an input, Playback without.
    bool wantsInput = false;

    // Android: may show the microphone prompt. Recovery's retries never ask.
    bool mayAskUser = false;
};

bool hasAudioSession();

// Drops options `category` cannot carry; iOS rejects the category over one.
SessionOptions getOptionsForCategory(const SessionOptions& options,
                                     SessionCategory category);

bool canRecord(SessionCategory category) noexcept;

// The config that puts the session back as `state` found it.
SessionConfig makeSessionConfig(const SessionState& state);

// For a stream recording beside the app's own (Speech's microphone): the route stays
// put. Empty where there is no session. See README.md.
SessionConfig makeRecordingSessionConfig(const SessionState& current);

// Also activates. NoError where there is no session; PERMISSION_DENIED (Android)
// for a refused input.
Error applySessionConfig(const SessionConfig& config,
                         const SessionRequest& request = {});

// Deactivates whatever holds it. A stream closing calls releaseSession instead.
Error deactivateSession();

// Stream backends only, one release per hold; the last release deactivates.
void holdSession() noexcept;
Error releaseSession();

int getSessionHolders() noexcept;

SessionState getSessionState();

} // namespace MakeASound
