// Voice processing (echo cancellation): the config flag, the routing decision, the
// refusal off Apple and the session a voice stream asks for, none of which needs
// hardware. One case opens a real voice-processing stream where the platform has
// one and the machine has a microphone and an output; it renders silence, and like
// the other device cases it returns without asserting where nothing can be opened.

#include <MakeASound/MakeASound.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/Time.h>

#include <atomic>
#include <chrono>
#include <cstdio>

namespace VoiceProcessingTests
{
using namespace nano;
using MakeASound::DeviceManager;
using MakeASound::Error;
using MakeASound::OtherAudioDucking;
using MakeASound::SessionCategory;
using MakeASound::SessionConfig;
using MakeASound::SessionMode;
using MakeASound::StreamConfig;
using MakeASound::StreamParameters;

namespace
{
StreamConfig makeVoiceConfig()
{
    auto input = MakeASound::DeviceInfo {};
    input.name = "Microphone";
    input.inputChannels = 1;

    auto config = StreamConfig {};
    config.input = StreamParameters(input, true);
    config.sampleRate = 16000;
    config.maxBlockSize = 256;
    config.voiceProcessing.enabled = true;

    return config;
}

auto tOffByDefault = test("VoiceProcessing/isOffUnlessAskedFor") = []
{
    auto options = MakeASound::VoiceProcessingOptions {};

    check(!options.enabled);
    check(!options.bypass);
    check(options.automaticGainControl);
    check(!options.muteOutput);
    check(options.ducking == OtherAudioDucking::Default);

    check(!StreamConfig {}.voiceProcessing.enabled);

    auto manager = DeviceManager {};
    check(!manager.getDefaultDuplexConfig().voiceProcessing.enabled);
    check(!manager.getDefaultOutputConfig().voiceProcessing.enabled);
    check(!manager.isUsingVoiceProcessing());
};

auto tRouting = test("VoiceProcessing/routesOnlyAConfigThatAsks") = []
{
    auto config = makeVoiceConfig();
    check(MakeASound::wantsVoiceProcessing(config));

    config.voiceProcessing.enabled = false;
    check(!MakeASound::wantsVoiceProcessing(config));

    // Sub-options alone do not turn it on.
    config.voiceProcessing.bypass = true;
    config.voiceProcessing.muteOutput = true;
    check(!MakeASound::wantsVoiceProcessing(config));
    check(MakeASound::validateVoiceProcessingConfig(config) == Error::NoError);
};

auto tValidation = test("VoiceProcessing/refusesWhatItCannotOpen") = []
{
    auto config = makeVoiceConfig();

    if (!MakeASound::isVoiceProcessingAvailable())
    {
        check(MakeASound::validateVoiceProcessingConfig(config)
              == Error::NOT_SUPPORTED);
        return;
    }

    check(MakeASound::validateVoiceProcessingConfig(config) == Error::NoError);

    auto noInput = config;
    noInput.input.reset();
    check(MakeASound::validateVoiceProcessingConfig(noInput)
          == Error::NO_DEVICES_FOUND);

    auto badRate = config;
    badRate.sampleRate = -1;
    check(MakeASound::validateVoiceProcessingConfig(badRate)
          == Error::INVALID_PARAMETER);
};

auto tRefusal = test("VoiceProcessing/failsClearlyInsteadOfOpeningWithoutIt") = []
{
    // A config the manager refuses before any backend sees it: off Apple because
    // there is no voice processing, on Apple because the sample rate is invalid (a
    // missing input is no refusal on iOS, where it is taken from the session).
    // Either way nothing is opened, the error is the manager's last error, and the
    // stream is not reported as a voice-processing one.
    auto manager = DeviceManager {};
    auto config = makeVoiceConfig();
    auto expected = Error::NOT_SUPPORTED;

    if (MakeASound::isVoiceProcessingAvailable())
    {
        config.sampleRate = -1;
        expected = Error::INVALID_PARAMETER;
    }

    check(manager.start(config, [](auto&) {}) == expected);
    check(!manager.isRunning());
    check(!manager.isUsingVoiceProcessing());
    check(manager.getLastError() == expected);
    check(!MakeASound::getErrorMessage(expected).empty());
    check(manager.getStreamSampleRate() == 0);

    manager.stop();
};

auto tOptionsBeforeStart =
    test("VoiceProcessing/recordsOptionsBeforeAStreamExists") = []
{
    auto manager = DeviceManager {};
    auto options = MakeASound::VoiceProcessingOptions {};
    options.enabled = true;
    options.bypass = true;

    check(manager.setVoiceProcessingOptions(options) == Error::NoError);
    check(!manager.isRunning());
};

auto tSessionConfig = test("VoiceProcessing/asksForAVoiceChatSession") = []
{
    auto base = SessionConfig {};
    base.category = SessionCategory::Playback;
    base.options.defaultToSpeaker = false;
    base.options.mixWithOthers = true;
    base.preferredSampleRate = 16000;

    auto voice = MakeASound::makeVoiceSessionConfig(base);

    check(voice.category == SessionCategory::PlayAndRecord);
    check(voice.mode == SessionMode::VoiceChat);
    check(voice.options.defaultToSpeaker);
    check(voice.options.mixWithOthers);
    check(voice.preferredSampleRate == 16000);

    base.mode = SessionMode::Default;
    check(MakeASound::makeVoiceSessionConfig(base).mode == SessionMode::VoiceChat);

    // A mode the app chose itself stands.
    base.mode = SessionMode::VideoChat;
    check(MakeASound::makeVoiceSessionConfig(base).mode == SessionMode::VideoChat);
};

auto tModeNames = test("AudioSession/everyModeHasAName") = []
{
    check(Miro::enumToString(SessionMode::Default) == "Default");
    check(Miro::enumToString(SessionMode::VoiceChat) == "VoiceChat");
    check(Miro::enumToString(SessionMode::VideoChat) == "VideoChat");
    check(Miro::enumToString(SessionMode::SpokenAudio) == "SpokenAudio");
    check(Miro::enumToString(SessionMode::Measurement) == "Measurement");

    check(Miro::enumToString(SessionCategory::Playback) == "Playback");
    check(Miro::enumToString(SessionCategory::Record) == "Record");
    check(Miro::enumToString(SessionCategory::PlayAndRecord) == "PlayAndRecord");
    check(Miro::enumToString(SessionCategory::Ambient) == "Ambient");

    // Unset leaves the session's mode alone, which is what every app got before.
    check(!SessionConfig {}.mode.has_value());
};

auto tSessionMode = test("AudioSession/appliesTheModeItIsGiven") = []
{
    if (!MakeASound::hasAudioSession())
        return;

    auto config = SessionConfig {};
    config.category = SessionCategory::Playback;
    config.mode = SessionMode::SpokenAudio;

    // The category and mode are set before activation, which a process with no
    // app around it may be refused; what is checked is what the session took.
    auto error = MakeASound::applySessionConfig(config);
    check(error == Error::NoError || error == Error::DEVICE_DISCONNECT);
    check(MakeASound::getSessionState().mode == SessionMode::SpokenAudio);

    config.mode = SessionMode::Default;
    MakeASound::applySessionConfig(config);
    check(MakeASound::getSessionState().mode == SessionMode::Default);

    MakeASound::deactivateSession();
};

auto tVoiceStream = test("VoiceProcessing/deliversCallbacksFromTheUnit") = []
{
    if (!MakeASound::isVoiceProcessingAvailable())
        return;

    auto manager = DeviceManager {};
    auto config = manager.getDefaultDuplexConfig();

    if (!config.input.has_value() || !config.output.has_value())
    {
        std::fprintf(stderr, "VoiceProcessing: no microphone and output, skipped\n");
        return;
    }

    config.sampleRate = 16000;
    config.maxBlockSize = 256;
    config.voiceProcessing.enabled = true;
    config.voiceProcessing.ducking = OtherAudioDucking::Minimum;

    auto callbacks = std::atomic<int> {0};
    auto badShape = std::atomic<int> {0};

    auto error = manager.start(
        config,
        [&](MakeASound::AudioCallbackInfo& info)
        {
            if (info.numInputs != 1 || info.sampleRate != 16000
                || info.numSamples > info.maxBlockSize || info.maxBlockSize != 256)
                badShape.fetch_add(1);

            // Silent: this runs on whatever machine runs the suite.
            for (auto channel: info.getOutput())
                channel.fill(0.0f);

            callbacks.fetch_add(1);
        });

    if (error != Error::NoError)
    {
        std::fprintf(stderr,
                     "VoiceProcessing: no stream here (%s), skipped\n",
                     MakeASound::getErrorMessage(error).c_str());
        manager.stop();
        return;
    }

    check(manager.isUsingVoiceProcessing());
    check(manager.getStreamSampleRate() == 16000);
    check(manager.getStreamBlockSize() == 256);

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);

    while (callbacks.load() < 20 && std::chrono::steady_clock::now() < deadline)
        eacp::Time::sleepMS(10);

    check(callbacks.load() >= 20);
    check(badShape.load() == 0);

    auto options = config.voiceProcessing;
    options.bypass = true;
    check(manager.setVoiceProcessingOptions(options) == Error::NoError);
    check(manager.isRunning());

    manager.stop();
    check(!manager.isRunning());

    // Back to an ordinary stream on the same manager: miniaudio again.
    config.voiceProcessing.enabled = false;
    config.input.reset();
    manager.start(config, [](auto&) {});
    check(!manager.isUsingVoiceProcessing());
    manager.stop();
};
} // namespace
} // namespace VoiceProcessingTests
