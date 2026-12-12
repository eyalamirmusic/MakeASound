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
} // namespace AudioSessionTests
