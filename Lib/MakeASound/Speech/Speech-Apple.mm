#import <AVFoundation/AVFoundation.h>
#import <Speech/Speech.h>

#include "MicrophoneInput.h"
#include "SpeechPlatform.h"

#include <eacp/Core/ObjC/AutoReleasePool.h>
#include <eacp/Core/ObjC/ObjC.h>
#include <eacp/Core/ObjC/Strings.h>

#include <algorithm>
#include <atomic>

// Apple's Speech framework, the same on iOS and macOS: an SFSpeechRecognizer for
// the locale, fed through an SFSpeechAudioBufferRecognitionRequest with mono
// blocks, from MicrophoneInput (a DeviceManager input stream) or from
// Recognizer::appendAudio. Its results arrive on the main queue. Nothing here asks
// the user for anything, or opens the microphone, without both usage descriptions
// in the Info.plist: the system ends an app that does.

namespace MakeASound::Speech
{
namespace
{
namespace ObjC = eacp::ObjC;
namespace Strings = eacp::Strings;

constexpr auto speechUsageKey = "NSSpeechRecognitionUsageDescription";
constexpr auto microphoneUsageKey = "NSMicrophoneUsageDescription";

bool hasUsageDescription(const char* key)
{
    id reason =
        [NSBundle.mainBundle objectForInfoDictionaryKey:Strings::toNSString(key)];

    return [reason isKindOfClass:[NSString class]] && ((NSString*) reason).length > 0;
}

bool hasUsageDescriptions(AudioInput input)
{
    return hasUsageDescription(speechUsageKey)
           && (input == AudioInput::AppProvided
               || hasUsageDescription(microphoneUsageKey));
}

Authorization fromSpeech(SFSpeechRecognizerAuthorizationStatus status)
{
    switch (status)
    {
        case SFSpeechRecognizerAuthorizationStatusAuthorized:
            return Authorization::Authorized;
        case SFSpeechRecognizerAuthorizationStatusDenied:
            return Authorization::Denied;
        case SFSpeechRecognizerAuthorizationStatusRestricted:
            return Authorization::Restricted;
        case SFSpeechRecognizerAuthorizationStatusNotDetermined:
            return Authorization::NotDetermined;
    }

    return Authorization::NotDetermined;
}

Authorization fromCapture(AVAuthorizationStatus status)
{
    switch (status)
    {
        case AVAuthorizationStatusAuthorized:
            return Authorization::Authorized;
        case AVAuthorizationStatusDenied:
            return Authorization::Denied;
        case AVAuthorizationStatusRestricted:
            return Authorization::Restricted;
        case AVAuthorizationStatusNotDetermined:
            return Authorization::NotDetermined;
    }

    return Authorization::NotDetermined;
}

Authorization getSpeechStatus()
{
    if (!hasUsageDescription(speechUsageKey))
        return Authorization::Unsupported;

    return fromSpeech([SFSpeechRecognizer authorizationStatus]);
}

Authorization getMicrophoneStatus()
{
    if (!hasUsageDescription(microphoneUsageKey))
        return Authorization::Unsupported;

    return fromCapture(
        [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]);
}

std::string describe(Authorization status)
{
    switch (status)
    {
        case Authorization::Authorized:
            return "authorized";
        case Authorization::Denied:
            return "denied";
        case Authorization::Restricted:
            return "restricted";
        case Authorization::NotDetermined:
            return "not determined";
        case Authorization::Unsupported:
            return "unsupported";
    }

    return {};
}

ObjC::Ptr<SFSpeechRecognizer> makeRecognizer(const std::string& locale)
{
    if (locale.empty())
        return {[[SFSpeechRecognizer alloc] init]};

    auto* identifier = Strings::toNSString(Detail::toLanguageTag(locale));
    auto* nsLocale = [NSLocale localeWithLocaleIdentifier:identifier];
    return {[[SFSpeechRecognizer alloc] initWithLocale:nsLocale]};
}

std::optional<float> getConfidence(SFTranscription* transcription)
{
    auto* segments = transcription.segments;

    if (segments.count == 0)
        return std::nullopt;

    auto total = 0.f;

    for (SFTranscriptionSegment* segment in segments)
        total += segment.confidence;

    if (total <= 0.f)
        return std::nullopt;

    return total / static_cast<float>(segments.count);
}

Error makeError(NSError* error)
{
    auto message = Strings::toStdString(error);
    auto domain = Strings::toStdString(error.domain);

    // "No speech detected".
    if (domain == "kAFAssistantErrorDomain" && error.code == 1110)
        return {ErrorCode::NoSpeech, message};

    return {ErrorCode::RecognitionFailed, message};
}

// Mono, whatever came in: the recognizer wants one voice, not a layout.
ObjC::Ptr<AVAudioPCMBuffer> makeMonoBuffer(const Detail::AudioBlock& block)
{
    auto format = ObjC::Ptr<AVAudioFormat> {
        [[AVAudioFormat alloc] initStandardFormatWithSampleRate:block.sampleRate
                                                       channels:1]};

    if (!format)
        return {};

    auto buffer = ObjC::Ptr<AVAudioPCMBuffer> {[[AVAudioPCMBuffer alloc]
        initWithPCMFormat:format.get()
            frameCapacity:static_cast<AVAudioFrameCount>(block.numFrames)]};

    if (!buffer)
        return {};

    buffer.get().frameLength = static_cast<AVAudioFrameCount>(block.numFrames);
    auto* out = buffer.get().floatChannelData[0];
    auto scale = 1.f / static_cast<float>(block.numChannels);

    for (auto frame = 0; frame < block.numFrames; ++frame)
    {
        auto* in = block.samples + frame * block.numChannels;
        auto sum = 0.f;

        for (auto channel = 0; channel < block.numChannels; ++channel)
            sum += in[channel];

        out[frame] = sum * scale;
    }

    return buffer;
}

// What the result handler and the session share, alive until both let go. Its
// microphone, when it has one, is created and destroyed on the main thread.
struct SessionCore
{
    ObjC::Ptr<SFSpeechRecognizer> recognizer;
    ObjC::Ptr<SFSpeechAudioBufferRecognitionRequest> request;
    ObjC::Ptr<SFSpeechRecognitionTask> task;
    OwningPointer<Detail::MicrophoneInput> microphone;
    Detail::SessionEvents events;
    std::atomic<bool> done = false;

    void append(const Detail::AudioBlock& block)
    {
        auto pool = ObjC::AutoReleasePool {};

        if (auto buffer = makeMonoBuffer(block))
            [request.get() appendAudioPCMBuffer:buffer.get()];
    }

    void endAudio()
    {
        if (microphone != nullptr)
        {
            microphone->stop();
            microphone.reset();
        }

        [request.get() endAudio];
    }

    void finish(std::optional<Error> error)
    {
        if (done.exchange(true))
            return;

        endAudio();
        events.finished(std::move(error));
    }

    void handle(SFSpeechRecognitionResult* result, NSError* error)
    {
        if (done)
            return;

        if (result != nil)
        {
            auto* best = result.bestTranscription;
            auto transcript = Transcript {};
            transcript.text = Strings::toStdString(best.formattedString);
            transcript.isFinal = result.isFinal;

            if (result.isFinal)
                transcript.confidence = getConfidence(best);

            events.transcript(transcript);

            if (result.isFinal)
            {
                finish(std::nullopt);
                return;
            }
        }

        if (error != nil)
            finish(makeError(error));
    }
};

std::optional<Error> openMicrophone(SessionCore& core,
                                    const RecognitionOptions& options)
{
    auto* target = &core;

    core.microphone = EA::makeOwned<Detail::MicrophoneInput>(
        [target](const float* samples,
                 int numFrames,
                 int numChannels,
                 double sampleRate)
        {
            if (!target->done)
                target->append({samples, numFrames, numChannels, sampleRate});
        });

    if (auto error = core.microphone->start(options.audioSession))
    {
        core.microphone.reset();
        return error;
    }

    return std::nullopt;
}

class AppleSession final : public Detail::Session
{
public:
    AppleSession(std::shared_ptr<SessionCore> coreToUse, AudioInput inputToUse)
        : core(std::move(coreToUse))
        , input(inputToUse)
    {
    }

    ~AppleSession() override
    {
        core->done = true;
        [core->task.get() cancel];
        core->task.release();
        core->endAudio();
    }

    void stop() override
    {
        if (!core->done)
            core->endAudio();
    }

    void appendAudio(const Detail::AudioBlock& block) override
    {
        if (input == AudioInput::AppProvided && !core->done)
            core->append(block);
    }

private:
    std::shared_ptr<SessionCore> core;
    AudioInput input;
};

std::optional<Error> preflight(const RecognitionOptions& options)
{
    if (!hasUsageDescriptions(options.input))
        return Error {
            ErrorCode::MissingUsageDescription,
            options.input == AudioInput::Microphone
                ? "The Info.plist needs NSSpeechRecognitionUsageDescription and "
                  "NSMicrophoneUsageDescription"
                : "The Info.plist needs NSSpeechRecognitionUsageDescription"};

    auto status = getAuthorizationStatus(options.input);

    if (status != Authorization::Authorized)
        return Error {ErrorCode::NotAuthorized,
                      "Speech recognition is " + describe(status)
                          + ": call requestAuthorization first"};

    return std::nullopt;
}

std::optional<Error> prepareRecognizer(SessionCore& core,
                                       const RecognitionOptions& options)
{
    core.recognizer = makeRecognizer(options.locale);

    if (!core.recognizer)
        return Error {ErrorCode::LocaleUnsupported,
                      "No recognizer for the locale '" + options.locale + "'"};

    auto* recognizer = core.recognizer.get();

    if (options.requireOnDevice && !recognizer.supportsOnDeviceRecognition)
        return Error {ErrorCode::OnDeviceUnavailable,
                      "No on-device recognition for this locale"};

    if (!recognizer.isAvailable)
        return Error {ErrorCode::RecognizerUnavailable,
                      "The recognizer is not available right now"};

    recognizer.queue = NSOperationQueue.mainQueue;

    auto* request = [[SFSpeechAudioBufferRecognitionRequest alloc] init];
    core.request = request;
    request.shouldReportPartialResults = options.reportPartialResults;
    request.requiresOnDeviceRecognition = options.requireOnDevice;

    if (@available(macOS 13.0, iOS 16.0, *))
        request.addsPunctuation = options.addPunctuation;

    return std::nullopt;
}

OwningPointer<Detail::Session> startSession(const RecognitionOptions& options,
                                            Detail::SessionEvents events)
{
    auto core = std::make_shared<SessionCore>();
    core->events = std::move(events);

    auto fail = [&core](Error error)
    {
        core->finish(std::move(error));
        return OwningPointer<Detail::Session> {};
    };

    if (auto error = preflight(options))
        return fail(*error);

    if (auto error = prepareRecognizer(*core, options))
        return fail(*error);

    // The task first, so the request has its consumer before the first block.
    auto handler = ^(SFSpeechRecognitionResult* result, NSError* error) {
      core->handle(result, error);
    };

    core->task = ObjC::attachPtr(
        [core->recognizer.get() recognitionTaskWithRequest:core->request.get()
                                             resultHandler:handler]);

    if (options.input == AudioInput::Microphone)
    {
        if (auto error = openMicrophone(*core, options))
        {
            [core->task.get() cancel];
            return fail(*error);
        }
    }

    return OwningPointer<Detail::Session> {new AppleSession(core, options.input)};
}
} // namespace

bool isSupported(AudioInput input)
{
    return hasUsageDescriptions(input);
}

bool isAvailable(const std::string& locale, bool onDevice)
{
    if (!hasUsageDescription(speechUsageKey))
        return false;

    auto recognizer = makeRecognizer(locale);

    return recognizer && recognizer.get().isAvailable
           && (!onDevice || recognizer.get().supportsOnDeviceRecognition);
}

Vector<std::string> getSupportedLocales()
{
    auto locales = Vector<std::string> {};

    for (NSLocale* locale in [SFSpeechRecognizer supportedLocales])
        locales.add(
            Detail::toLanguageTag(Strings::toStdString(locale.localeIdentifier)));

    std::sort(locales.begin(), locales.end());
    return locales;
}

Authorization getAuthorizationStatus(AudioInput input)
{
    auto speech = getSpeechStatus();

    if (input == AudioInput::AppProvided)
        return speech;

    return Detail::combine(speech, getMicrophoneStatus());
}

void Detail::requestAuthorizationNative(AudioInput input,
                                        AuthorizationCallback onResult)
{
    if (getAuthorizationStatus(input) != Authorization::NotDetermined)
    {
        onResult(getAuthorizationStatus(input));
        return;
    }

    auto askMicrophone = [input, onResult]
    {
        auto needsMicrophone = input == AudioInput::Microphone
                               && getMicrophoneStatus() == Authorization::NotDetermined
                               && getSpeechStatus() == Authorization::Authorized;

        if (!needsMicrophone)
        {
            onResult(getAuthorizationStatus(input));
            return;
        }

        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                 completionHandler:^(BOOL) {
                                   onResult(getAuthorizationStatus(input));
                                 }];
    };

    if (getSpeechStatus() != Authorization::NotDetermined)
    {
        askMicrophone();
        return;
    }

    [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus) {
      askMicrophone();
    }];
}

Detail::SessionFactory Detail::getNativeSessions()
{
    return startSession;
}
} // namespace MakeASound::Speech
