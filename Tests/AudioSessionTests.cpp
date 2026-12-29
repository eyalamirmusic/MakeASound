// Which session options reach the platform. Pure decision logic: iOS is the only
// platform with a session, but what it accepts is decided here, so it runs anywhere
// the library builds. The simulator accepts what a phone refuses, so a phone is the
// only other place this would show.

#include <MakeASound/MakeASound.h>

#include <NanoTest/NanoTest.h>

namespace AudioSessionTests
{
using namespace nano;
using MakeASound::SessionCategory;
using MakeASound::SessionOptions;

SessionOptions everyOption()
{
    auto options = SessionOptions {};
    options.mixWithOthers = true;
    options.duckOthers = true;
    options.defaultToSpeaker = true;
    options.allowBluetooth = true;
    options.allowAirPlay = true;

    return options;
}

auto tPlaybackOptions =
    test("AudioSession/outputOnlyCategoriesAskForNothingTheyCannotTake") = []
{
    // The defaults allow Bluetooth and AirPlay. A phone refuses setCategory for
    // Playback with either (Bluetooth HFP is input, A2DP and AirPlay are implicit
    // there and cannot be set), so the stream never opened: INVALID_PARAMETER from
    // start(). Only mixing and ducking survive in Playback.
    auto playback =
        MakeASound::getOptionsForCategory(everyOption(), SessionCategory::Playback);

    check(playback.mixWithOthers);
    check(playback.duckOthers);
    check(!playback.allowBluetooth);
    check(!playback.allowAirPlay);
    check(!playback.defaultToSpeaker);

    // Ambient mixes by itself and cannot be told to, nor to duck.
    auto ambient =
        MakeASound::getOptionsForCategory(everyOption(), SessionCategory::Ambient);

    check(!ambient.mixWithOthers);
    check(!ambient.duckOthers);
    check(!ambient.defaultToSpeaker);
    check(!ambient.allowBluetooth);
    check(!ambient.allowAirPlay);
};

auto tDefaultPlayback = test("AudioSession/defaultPlaybackAsksForNoOptions") = []
{
    auto playback = MakeASound::getOptionsForCategory(SessionOptions {},
                                                      SessionCategory::Playback);

    check(!playback.mixWithOthers);
    check(!playback.duckOthers);
    check(!playback.defaultToSpeaker);
    check(!playback.allowBluetooth);
    check(!playback.allowAirPlay);
};

auto tCaptureOptions =
    test("AudioSession/captureCategoriesKeepTheRoutesTheyCanUse") = []
{
    auto duplex = MakeASound::getOptionsForCategory(everyOption(),
                                                    SessionCategory::PlayAndRecord);

    check(duplex.mixWithOthers);
    check(duplex.duckOthers);
    check(duplex.defaultToSpeaker);
    check(duplex.allowBluetooth);
    check(duplex.allowAirPlay);

    // Record takes a Bluetooth microphone, and nothing about output or mixing.
    auto record =
        MakeASound::getOptionsForCategory(everyOption(), SessionCategory::Record);

    check(record.allowBluetooth);
    check(!record.allowAirPlay);
    check(!record.mixWithOthers);
    check(!record.duckOthers);
    check(!record.defaultToSpeaker);
};

auto tNothingAdded = test("AudioSession/filteringNeverAddsAnOption") = []
{
    for (auto category: {SessionCategory::Playback,
                         SessionCategory::Record,
                         SessionCategory::PlayAndRecord,
                         SessionCategory::Ambient})
    {
        auto none = SessionOptions {};
        none.defaultToSpeaker = false;
        none.allowBluetooth = false;
        none.allowAirPlay = false;

        auto taken = MakeASound::getOptionsForCategory(none, category);

        check(!taken.mixWithOthers);
        check(!taken.duckOthers);
        check(!taken.defaultToSpeaker);
        check(!taken.allowBluetooth);
        check(!taken.allowAirPlay);
    }
};

auto tCanRecord = test("AudioSession/onlyCaptureCategoriesRecord") = []
{
    check(MakeASound::canRecord(SessionCategory::Record));
    check(MakeASound::canRecord(SessionCategory::PlayAndRecord));
    check(!MakeASound::canRecord(SessionCategory::Playback));
    check(!MakeASound::canRecord(SessionCategory::Ambient));
};

// A Playback session as an app's own output stream leaves it.
MakeASound::SessionState runningPlayback()
{
    auto state = MakeASound::SessionState {};
    state.available = true;
    state.category = SessionCategory::Playback;
    state.options.mixWithOthers = true;
    state.options.defaultToSpeaker = false;
    state.options.allowBluetooth = false;
    state.options.allowAirPlay = false;
    state.mode = MakeASound::SessionMode::Measurement;
    state.sampleRate = 44100;
    state.blockSize = 256;

    return state;
}

auto tSessionConfig = test("AudioSession/aStateGivesTheConfigThatPutsItBack") = []
{
    auto state = runningPlayback();
    auto config = MakeASound::makeSessionConfig(state);

    check(config.category == SessionCategory::Playback);
    check(config.mode == MakeASound::SessionMode::Measurement);
    check(config.options.mixWithOthers);
    check(!config.options.defaultToSpeaker);
    check(config.preferredSampleRate == 44100);
    check(config.preferredBlockSize == 256);
};

auto tRecordingFromPlayback =
    test("AudioSession/recordingBesidePlaybackBecomesPlayAndRecord") = []
{
    auto recording = MakeASound::makeRecordingSessionConfig(runningPlayback());

    check(recording.category == SessionCategory::PlayAndRecord);
    check(recording.options.defaultToSpeaker);
    check(recording.options.mixWithOthers);
    check(recording.mode == MakeASound::SessionMode::Measurement);

    // The running stream's route is the one asked for, so it does not move.
    check(recording.preferredSampleRate == 44100);
    check(recording.preferredBlockSize == 256);
};

auto tRecordingKeepsACaptureSession =
    test("AudioSession/recordingKeepsASessionThatAlreadyRecords") = []
{
    for (auto category: {SessionCategory::Record, SessionCategory::PlayAndRecord})
    {
        auto state = runningPlayback();
        state.category = category;
        state.mode = MakeASound::SessionMode::VoiceChat;

        auto recording = MakeASound::makeRecordingSessionConfig(state);

        check(recording.category == category);
        check(recording.mode == MakeASound::SessionMode::VoiceChat);
        check(!recording.options.defaultToSpeaker);
    }
};

auto tRecordingSpokenAudio =
    test("AudioSession/recordingDropsAModePlayAndRecordRefuses") = []
{
    auto state = runningPlayback();
    state.mode = MakeASound::SessionMode::SpokenAudio;

    auto recording = MakeASound::makeRecordingSessionConfig(state);

    check(recording.category == SessionCategory::PlayAndRecord);
    check(recording.mode == MakeASound::SessionMode::Default);
};

auto tRecordingWithoutSession =
    test("AudioSession/recordingWithNoSessionFollowsTheStream") = []
{
    auto recording = MakeASound::makeRecordingSessionConfig({});

    check(!recording.category.has_value());
    check(!recording.mode.has_value());
    check(recording.preferredSampleRate == 0);
    check(recording.preferredBlockSize == 0);
};

auto tHolders = test("AudioSession/theLastStreamToLetGoReleasesTheSession") = []
{
    auto before = MakeASound::getSessionHolders();

    MakeASound::holdSession();
    MakeASound::holdSession();
    check(MakeASound::getSessionHolders() == before + 2);

    MakeASound::releaseSession();
    check(MakeASound::getSessionHolders() == before + 1);

    MakeASound::releaseSession();
    check(MakeASound::getSessionHolders() == before);

    // A release with nothing held leaves the count at zero.
    if (before == 0)
    {
        MakeASound::releaseSession();
        check(MakeASound::getSessionHolders() == 0);
    }
};

auto tStreamHolds = test("AudioSession/anOpenStreamHoldsTheSession") = []
{
    auto devices = MakeASound::DeviceManager {};
    auto config = devices.getDefaultOutputConfig();

    // A machine with no output (a headless runner) has nothing to hold it.
    if (!config.output.has_value())
        return;

    auto before = MakeASound::getSessionHolders();

    auto silence = [](MakeASound::AudioCallbackInfo& info)
    {
        auto output = info.getOutput();
        output.clear();
    };

    if (devices.start(config, silence) != MakeASound::Error::NoError)
        return;

    check(MakeASound::getSessionHolders() == before + 1);

    devices.stop();
    check(MakeASound::getSessionHolders() == before);
};
} // namespace AudioSessionTests
