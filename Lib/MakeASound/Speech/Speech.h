#pragma once

#include "../Common/Common.h"

#include <eacp/Core/Threads/Mutex.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

// Speech to text: the words someone says into the microphone, or into audio the
// app hands over, as partial transcripts while they speak and a final one when they
// stop.
//
// Apple's Speech framework (SFSpeechRecognizer) on iOS and macOS. Everywhere else
// the same calls exist and answer Unsupported through the same callbacks, so no
// symbol is missing.
//
// The microphone is MakeASound's: a DeviceManager input stream, opened in the
// session AudioSession.h describes, never an audio engine or session of the
// recognizer's own. An app already running a stream with an input side passes its
// blocks in through an AudioFeed (AudioFeed.h) instead.
//
// Every callback runs on the main thread, on a later turn of the event loop: never
// from inside the call that caused it.
namespace MakeASound::Speech
{
enum class Authorization
{
    Authorized,

    // The user refused speech recognition or the microphone, now or earlier
    // (Settings, then Privacy & Security, turns it back on).
    Denied,

    // A device policy forbids it; the user cannot grant it either.
    Restricted,

    // Never asked: requestAuthorization asks.
    NotDetermined,

    // No recognizer on this platform, or the app's Info.plist lacks a usage
    // description it needs (see isSupported).
    Unsupported
};

enum class AudioInput
{
    // The Recognizer opens the default input device itself, through a
    // DeviceManager of its own (see AudioSessionPolicy).
    Microphone,

    // The app hands blocks over with Recognizer::appendAudio, or an AudioFeed, from
    // whatever it already records with. No stream is opened, the microphone is not
    // asked for, and the audio session is left alone.
    AppProvided
};

// What AudioInput::Microphone does to iOS's audio session, which the whole app
// shares and which the app's own streams already set up. Everywhere else there is
// no session (hasAudioSession() is false) and both behave alike.
enum class AudioSessionPolicy
{
    // Recording needs the Record or PlayAndRecord category. When the session is
    // already in one, nothing changes. Otherwise the microphone's stream opens with
    // makeRecordingSessionConfig(getSessionState()): PlayAndRecord with the
    // session's own options, mode, rate and block size, plus defaultToSpeaker so
    // playback stays on the speaker. When the session ends, a session another
    // stream still holds gets its category, options and mode back; one nothing
    // holds is deactivated, as any stream's close does. Changing the category is a
    // route change the app's own streams see, so an app that records anyway is
    // better off opening its own stream in PlayAndRecord and using AppProvided.
    ConfigureIfNeeded,

    // Never changed. If its category cannot record, the session ends with
    // ErrorCode::AudioSession: the app configures the session itself.
    LeaveAlone
};

struct RecognitionOptions
{
    // A BCP 47 tag such as "en-US" ("en_US" works too). Empty means the user's
    // current locale.
    std::string locale;

    // Recognize on the device only, never on a server. If this locale has no
    // on-device model, the session ends with ErrorCode::OnDeviceUnavailable.
    bool requireOnDevice = false;

    // Transcripts while the user speaks (isFinal false), not only the last.
    bool reportPartialResults = true;

    // Punctuation in the transcript, where the platform can (iOS 16, macOS 13).
    bool addPunctuation = false;

    AudioInput input = AudioInput::Microphone;
    AudioSessionPolicy audioSession = AudioSessionPolicy::ConfigureIfNeeded;
};

struct Transcript
{
    // Everything heard so far in this session, not only the latest words.
    std::string text;

    // The last transcript of the session; nothing else follows but onEnded.
    bool isFinal = false;

    // 0 to 1, where the platform reports it: on Apple, final transcripts only.
    std::optional<float> confidence;
};

enum class ErrorCode
{
    // No recognizer on this platform.
    Unsupported,

    // The Info.plist lacks NSSpeechRecognitionUsageDescription, or
    // NSMicrophoneUsageDescription for AudioInput::Microphone. The system would
    // end the app at the first request, so none is made.
    MissingUsageDescription,

    // authorizationStatus() is not Authorized: call requestAuthorization first.
    NotAuthorized,

    // No recognizer for RecognitionOptions::locale.
    LocaleUnsupported,

    // requireOnDevice, and this locale has no on-device model.
    OnDeviceUnavailable,

    // The recognizer exists but cannot run now (often: no network for a
    // server-backed locale).
    RecognizerUnavailable,

    // The audio session could not be made to record, or its category cannot
    // record under AudioSessionPolicy::LeaveAlone.
    AudioSession,

    // No input device, or its stream would not open.
    AudioInput,

    // The session ran, but nobody said anything it could recognize.
    NoSpeech,

    // Anything else the recognizer reported.
    RecognitionFailed
};

struct Error
{
    ErrorCode code = ErrorCode::RecognitionFailed;
    std::string message;
};

using AuthorizationCallback = std::function<void(Authorization status)>;

// Whether this platform has a recognizer and the app carries what it needs to use
// it with `input`: on iOS and macOS, NSSpeechRecognitionUsageDescription in the
// Info.plist, and NSMicrophoneUsageDescription too for the microphone. Add them
// with eacp_add_plist_entries.
bool isSupported(AudioInput input = AudioInput::Microphone);

// Whether a recognizer for `locale` (empty: the user's) can run now, and on the
// device alone if `onDevice`. False wherever isSupported(AppProvided) is. Asks
// nobody for anything and needs no authorization.
bool isAvailable(const std::string& locale = {}, bool onDevice = false);

// The locales the platform can recognize, as BCP 47 tags ("en-US"), sorted. Empty
// where there is no recognizer.
Vector<std::string> getSupportedLocales();

// Speech recognition's authorization combined with the microphone's (for
// AudioInput::Microphone): the more restrictive of the two.
Authorization getAuthorizationStatus(AudioInput input = AudioInput::Microphone);

// Asks the user for whatever getAuthorizationStatus(input) still lacks: speech
// recognition, then the microphone. Answers once, on the main thread, with the new
// status. Asks nothing, and answers the current status, where it is already
// decided, unsupported, or the app is headless. May be called from any thread.
void requestAuthorization(
    AudioInput input = AudioInput::Microphone,
    AuthorizationCallback onResult = [](Authorization) {});

namespace Detail
{
// One block of app-provided audio, float samples, interleaved when there is more
// than one channel.
struct AudioBlock
{
    const float* samples = nullptr;
    int numFrames = 0;
    int numChannels = 1;
    double sampleRate = 0.0;
};

// What a running backend session reports, from any thread. `finished` is the end
// of the session, called once, with the error that ended it if any.
struct SessionEvents
{
    std::function<void(Transcript)> transcript = [](Transcript) {};
    std::function<void(std::optional<Error>)> finished = [](std::optional<Error>) {};
};

// A backend's running session. stop() ends the audio and lets the final transcript
// and `finished` arrive; destroying it cancels, after which its events may still
// be called but are ignored.
class Session
{
public:
    virtual ~Session() = default;

    virtual void stop() = 0;

    // Called from any thread, serialized with stop() and destruction.
    virtual void appendAudio(const AudioBlock&) {}
};

using SessionFactory = std::function<OwningPointer<Session>(
    const RecognitionOptions& options, SessionEvents events)>;

// The platform's sessions: Apple's Speech framework, or one that finishes at once
// with ErrorCode::Unsupported.
SessionFactory getNativeSessions();

// The more restrictive of two statuses.
Authorization combine(Authorization first, Authorization second) noexcept;

// "en_US" and "en-US" alike become "en-US".
std::string toLanguageTag(std::string locale);

// Whether `block` is something appendAudio can pass on.
bool isUsable(const AudioBlock& block) noexcept;
} // namespace Detail

// One recognition session at a time, from start() to onEnded. Use it from the main
// thread; appendAudio alone may come from any thread.
//
// The rules every platform keeps:
// - start() answers on a later turn: zero or more onTranscript calls, the last one
//   isFinal where the platform reached a final transcript, then at most one
//   onError, then exactly one onEnded.
// - stop() ends the audio; the final transcript and onEnded follow.
// - cancel() ends it at once: nothing more is called for that session, not even
//   onEnded.
// - Destroying the Recognizer cancels.
class Recognizer
{
public:
    Recognizer();

    // A Recognizer backed by `factory` in place of the platform's: for tests.
    explicit Recognizer(Detail::SessionFactory factory);

    ~Recognizer();

    Recognizer(const Recognizer&) = delete;
    Recognizer& operator=(const Recognizer&) = delete;

    std::function<void(const Transcript&)> onTranscript = [](const Transcript&) {};
    std::function<void(const Error&)> onError = [](const Error&) {};
    std::function<void()> onEnded = [] {};

    // Starts a session. False, with nothing called, while one is running
    // (isRunning()); true otherwise, and onEnded follows unless cancelled.
    // Authorization is not asked for here: a session started without it ends with
    // ErrorCode::NotAuthorized.
    bool start(const RecognitionOptions& options = {});

    void stop();
    void cancel();

    // True from start() until onEnded is called or cancel().
    bool isRunning() const noexcept;

    // Audio for a session started with AudioInput::AppProvided: `numFrames`
    // frames of `numChannels` interleaved float samples at `sampleRate`. Copied
    // before it returns. May be called from any thread, but it takes a lock and
    // allocates, so an audio callback hands its blocks to an AudioFeed instead.
    // Ignored when no such session is running.
    void appendAudio(const float* samples,
                     int numFrames,
                     int numChannels,
                     double sampleRate);

private:
    struct Shared;

    void finish(std::optional<Error> error);
    void endSession();

    Detail::SessionFactory factory;
    std::shared_ptr<Shared> shared;
    bool running = false;

    eacp::Threads::Mutex sessionLock;
    OwningPointer<Detail::Session> session;
};
} // namespace MakeASound::Speech
