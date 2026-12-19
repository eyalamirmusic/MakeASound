#pragma once

#include "../Common/Common.h"

#include <eacp/Core/Threads/Mutex.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

// Every callback runs on the main thread, never inside the call that caused it.
namespace MakeASound::Speech
{
enum class Authorization
{
    Authorized,
    Denied,
    Restricted,
    NotDetermined,

    // No recognizer, or the Info.plist lacks a usage description it needs.
    Unsupported
};

enum class AudioInput
{
    Microphone,

    // Blocks come in through Recognizer::appendAudio or an AudioFeed.
    AppProvided
};

// What AudioInput::Microphone may do to iOS's shared audio session.
enum class AudioSessionPolicy
{
    // PlayAndRecord while recording, if the category cannot record.
    ConfigureIfNeeded,
    LeaveAlone
};

struct RecognitionOptions
{
    // A BCP 47 tag ("en-US" or "en_US"); empty is the user's locale.
    std::string locale;

    bool requireOnDevice = false;
    bool reportPartialResults = true;

    // Where the platform can (iOS 16, macOS 13).
    bool addPunctuation = false;

    AudioInput input = AudioInput::Microphone;
    AudioSessionPolicy audioSession = AudioSessionPolicy::ConfigureIfNeeded;
};

struct Transcript
{
    // Everything heard so far in this session.
    std::string text;

    bool isFinal = false;

    // 0 to 1; on Apple, final transcripts only.
    std::optional<float> confidence;
};

enum class ErrorCode
{
    Unsupported,
    MissingUsageDescription,
    NotAuthorized,
    LocaleUnsupported,
    OnDeviceUnavailable,
    RecognizerUnavailable,
    AudioSession,
    AudioInput,
    NoSpeech,
    RecognitionFailed
};

struct Error
{
    ErrorCode code = ErrorCode::RecognitionFailed;
    std::string message;
};

using AuthorizationCallback = std::function<void(Authorization status)>;

// False on Apple without the usage descriptions `input` needs in the Info.plist.
bool isSupported(AudioInput input = AudioInput::Microphone);

// Needs no authorization.
bool isAvailable(const std::string& locale = {}, bool onDevice = false);

// BCP 47 tags, sorted.
Vector<std::string> getSupportedLocales();

Authorization getAuthorizationStatus(AudioInput input = AudioInput::Microphone);

// Any thread; answers once, on the main thread.
void requestAuthorization(
    AudioInput input = AudioInput::Microphone,
    AuthorizationCallback onResult = [](Authorization) {});

namespace Detail
{
// Interleaved float samples.
struct AudioBlock
{
    const float* samples = nullptr;
    int numFrames = 0;
    int numChannels = 1;
    double sampleRate = 0.0;
};

// Called from any thread; `finished` exactly once.
struct SessionEvents
{
    std::function<void(Transcript)> transcript = [](Transcript) {};
    std::function<void(std::optional<Error>)> finished = [](std::optional<Error>) {};
};

// Destroying it cancels; events may still arrive afterwards.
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

SessionFactory getNativeSessions();

// The more restrictive of the two.
Authorization combine(Authorization first, Authorization second) noexcept;

// "en_US" becomes "en-US".
std::string toLanguageTag(std::string locale);

bool isUsable(const AudioBlock& block) noexcept;
} // namespace Detail

// Main thread only, except appendAudio. Callback order: Speech/README.md.
class Recognizer
{
public:
    Recognizer();

    explicit Recognizer(Detail::SessionFactory factory);

    ~Recognizer();

    Recognizer(const Recognizer&) = delete;
    Recognizer& operator=(const Recognizer&) = delete;

    std::function<void(const Transcript&)> onTranscript = [](const Transcript&) {};
    std::function<void(const Error&)> onError = [](const Error&) {};
    std::function<void()> onEnded = [] {};

    // False, with nothing called, while running; otherwise onEnded follows.
    bool start(const RecognitionOptions& options = {});

    void stop();

    // Nothing more is called for this session, not even onEnded.
    void cancel();

    bool isRunning() const noexcept;

    // Any thread but the audio thread: it locks and allocates. Copies `samples`.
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
