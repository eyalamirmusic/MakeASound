// Which audio backends a web executable has, and which one it falls back to,
// as far as node shows it: built once without threads and once as THREADS,
// which also links the AudioWorklet backend. Node has no AudioContext, so
// neither Web Audio backend comes up and the device library ends on miniaudio's
// null one, the way a browser without the worklet's needs falls through to the
// ScriptProcessor. No device is opened.

#include <MakeASound/MakeASound.h>
#include <MakeASound/MiniAudio/CustomBackend.h>

#include <eacp/Core/Platform/Platform.h>

#include <NanoTest/NanoTest.h>

namespace WebAudioBackendTests
{
using namespace nano;
using namespace MakeASound;

auto tLinked = test("WebAudioBackend/theWorkletIsLinkedIntoThreadsOnly") = []
{
    auto expected =
        eacp::Platform::hasThreads() ? Backend::AudioWorklet : Backend::Unknown;

    check(MiniAudio::getCustomBackend() == expected);
};

auto tFallsThrough = test("WebAudioBackend/fallsThroughWhereNoneComesUp") = []
{
    auto devices = DeviceManager {};

    check(devices.getBackend() == Backend::Null);

    auto available = devices.getAvailableBackends();
    check(!available.contains(Backend::AudioWorklet));
    check(!available.contains(Backend::WebAudio));
};

// Named, a backend is the only one tried: no quiet fallback to another.
auto tNamed = test("WebAudioBackend/aNamedBackendDoesNotFallBack") = []
{
    auto devices = DeviceManager {};

    check(devices.setBackend(Backend::AudioWorklet) != Error::NoError);
    check(devices.getBackend() == Backend::Unknown);

    check(devices.setBackend(Backend::WebAudio) != Error::NoError);
    check(devices.setBackend(Backend::Unknown) == Error::NoError);
    check(devices.getBackend() == Backend::Null);
};
} // namespace WebAudioBackendTests
