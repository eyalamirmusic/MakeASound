// The AudioWorklet backend in a real browser, in three runs of two seconds: the
// default output, then again once that stream has stopped (its context closed),
// then a duplex stream on Chrome's fake microphone. Every block must come on the
// worklet's thread, one render quantum long. Whether the duplex run heard the
// microphone is reported, not required: on macOS, getUserMedia waits on the OS's
// microphone permission for Chrome, which a headless run never gets. Served by Serve.mjs to headless Chrome with its audio muted; the
// output stays silent anyway, since nothing is written to it.

#include <MakeASound/MakeASound.h>

#include <emscripten/emscripten.h>
#include <emscripten/webaudio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>

// WorkletSmoke.js: hands the result to Serve.mjs.
extern "C" void worklet_smoke_report(int passed, const char* message);

namespace WorkletSmoke
{
using namespace MakeASound;

auto blocks = std::atomic<int> {0};
auto offTheWorklet = std::atomic<int> {0};
auto largestBlock = std::atomic<int> {0};
auto heardInput = std::atomic<bool> {false};

// Never destroyed: the program lives on in the page after main() returns.
auto* devices = static_cast<DeviceManager*>(nullptr);
auto runs = std::array<int, 3> {};
auto blockSize = 0;

void finish(bool passed, const char* what)
{
    auto message = std::array<char, 320> {};
    std::snprintf(message.data(),
                  message.size(),
                  "%s: blocks per run %d, %d, %d; %d off the worklet; largest %d "
                  "frames, stream block size %d; input %s",
                  what,
                  runs[0],
                  runs[1],
                  runs[2],
                  offTheWorklet.load(),
                  largestBlock.load(),
                  blockSize,
                  heardInput ? "heard" : "silent");
    worklet_smoke_report(passed ? 1 : 0, message.data());
}

void onBlock(AudioCallbackInfo& info)
{
    if (!emscripten_current_thread_is_audio_worklet())
        ++offTheWorklet;

    if (info.numSamples > largestBlock)
        largestBlock = info.numSamples;

    for (auto ch = 0; ch < info.numInputs; ++ch)
    {
        const auto* input = info.inputChannels[ch];

        for (auto i = 0; i < info.numSamples; ++i)
            if (std::abs(input[i]) > 0.0f)
                heardInput = true;
    }

    ++blocks;
}

void checkRun(void* run);

void startRun(int run)
{
    auto config = run == 2 ? devices->getDefaultDuplexConfig()
                           : devices->getDefaultOutputConfig();

    if (run == 2 && !config.input)
        return finish(false, "FAIL: no microphone to open");

    if (devices->start(config, onBlock) != Error::NoError)
        return finish(false, "FAIL: a start failed");

    emscripten_set_timeout(&checkRun, 2000, reinterpret_cast<void*>(run));
}

void checkRun(void* runPointer)
{
    auto run = static_cast<int>(reinterpret_cast<intptr_t>(runPointer));

    blockSize = std::max(blockSize, devices->getStreamBlockSize());
    devices->stop();
    runs[run] = blocks.exchange(0);

    if (run < 2)
        return startRun(run + 1);

    auto passed = std::ranges::all_of(runs, [](auto count) { return count > 0; })
                  && offTheWorklet == 0 && largestBlock == blockSize
                  && blockSize <= 128;
    finish(passed, passed ? "PASS" : "FAIL");
}
} // namespace WorkletSmoke

int main()
{
    using namespace WorkletSmoke;

    devices = new DeviceManager();

    if (devices->getBackend() != Backend::WebAudio)
        finish(false, "FAIL: the backend is not Web Audio");
    else
        startRun(0);

    return 0;
}
