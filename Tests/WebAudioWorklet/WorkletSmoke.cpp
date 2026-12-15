// The AudioWorklet backend in a real browser: the default output plays two
// seconds of silence, stops (the stream's context closes), starts again and
// plays once more. Each run must reach the callback, on the worklet's thread.
// Served by Serve.mjs to headless Chrome with its audio muted.

#include <MakeASound/MakeASound.h>

#include <emscripten/emscripten.h>
#include <emscripten/webaudio.h>

#include <array>
#include <atomic>
#include <cstdio>

// WorkletSmoke.js: hands the result to Serve.mjs.
extern "C" void worklet_smoke_report(int passed, const char* message);

namespace WorkletSmoke
{
using namespace MakeASound;

auto blocks = std::atomic<int> {0};
auto offTheWorklet = std::atomic<int> {0};

// Never destroyed: the program lives on in the page after main() returns.
auto* devices = static_cast<DeviceManager*>(nullptr);
auto firstRun = 0;

void finish(bool passed, const char* what)
{
    auto message = std::array<char, 256> {};
    std::snprintf(message.data(),
                  message.size(),
                  "%s: first run %d blocks, second run %d, %d off the worklet",
                  what,
                  firstRun,
                  blocks.load(),
                  offTheWorklet.load());
    worklet_smoke_report(passed ? 1 : 0, message.data());
}

void onBlock(AudioCallbackInfo&)
{
    if (!emscripten_current_thread_is_audio_worklet())
        ++offTheWorklet;

    ++blocks;
}

Error startStream()
{
    return devices->start(devices->getDefaultOutputConfig(), onBlock);
}

void checkSecondRun(void*)
{
    devices->stop();

    auto passed = firstRun > 0 && blocks > 0 && offTheWorklet == 0;
    finish(passed, passed ? "PASS" : "FAIL");
}

void checkFirstRun(void*)
{
    devices->stop();
    firstRun = blocks.exchange(0);

    if (auto error = startStream(); error != Error::NoError)
        return finish(false, "FAIL: the second start failed");

    emscripten_set_timeout(&checkSecondRun, 2000, nullptr);
}
} // namespace WorkletSmoke

int main()
{
    using namespace WorkletSmoke;

    devices = new DeviceManager();

    if (devices->getBackend() != Backend::WebAudio)
    {
        finish(false, "FAIL: the backend is not Web Audio");
        return 0;
    }

    if (auto error = startStream(); error != Error::NoError)
    {
        finish(false, "FAIL: the first start failed");
        return 0;
    }

    emscripten_set_timeout(&checkFirstRun, 2000, nullptr);
    return 0;
}
