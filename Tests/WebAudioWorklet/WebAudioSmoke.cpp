// The web's audio backends in a real browser, built twice: as a THREADS
// executable, which gets the AudioWorklet backend, and as a one-thread one,
// which has only miniaudio's ScriptProcessor. Each run plays two seconds: the
// THREADS build first forces the ScriptProcessor (setBackend), then every build
// plays the default output, again once that stream has stopped (its context
// closed), and a duplex stream on Chrome's fake microphone. Every block must
// come on the thread its backend runs on (the worklet's, or the page's for a
// ScriptProcessor or the worklet backend's fallback) and be as long as the
// stream says, one render quantum on the worklet backend. Whether the duplex run
// heard the microphone is reported, not required: on macOS getUserMedia waits on
// the OS's permission for Chrome, which a headless run never gets, and until it
// resolves miniaudio's ScriptProcessor plays nothing at all, so its duplex run
// may see no block there.
//
// Served by Serve.mjs to headless Chrome, muted, into a fake output; nothing is
// written to the output anyway. ?refuse makes every worklet fail to start, so
// the worklet backend's ScriptProcessor fallback carries the stream.

#include <MakeASound/MakeASound.h>

#include <eacp/Core/Platform/Platform.h>

#include <emscripten/emscripten.h>
#include <emscripten/threading.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

// WebAudioSmoke.js: hands the result to Serve.mjs, and says whether the page
// refuses worklets.
extern "C" void web_audio_smoke_report(int passed, const char* message);
extern "C" int web_audio_smoke_refuses_worklets();

namespace WebAudioSmoke
{
using namespace MakeASound;

struct Run
{
    Backend forced = Backend::Unknown;
    bool duplex = false;
};

auto blocks = std::atomic<int> {0};
auto onTheWorklet = std::atomic<int> {0};
auto largestBlock = std::atomic<int> {0};
auto heardInput = std::atomic<bool> {false};

// Never destroyed: the program lives on in the page after main() returns.
auto* devices = static_cast<DeviceManager*>(nullptr);
auto runs = std::vector<Run> {};
auto current = 0;
auto forcedNow = Backend::Unknown;
auto summary = std::string {};
auto passed = true;

void finish(const char* why = nullptr)
{
    if (why != nullptr)
    {
        passed = false;
        summary += why;
    }

    summary += heardInput ? " input heard" : " input silent";
    summary = (passed ? "PASS:" : "FAIL:") + summary;
    web_audio_smoke_report(passed ? 1 : 0, summary.c_str());
}

void onBlock(AudioCallbackInfo& info)
{
    // Off the page's thread is on the worklet's: nothing else runs audio.
    // (emscripten_current_thread_is_audio_worklet exists only with one linked.)
    if (!emscripten_is_main_runtime_thread())
        ++onTheWorklet;

    if (info.numSamples > largestBlock)
        largestBlock = info.numSamples;

    for (auto ch = 0; ch < info.numInputs; ++ch)
        for (auto i = 0; i < info.numSamples; ++i)
            if (std::abs(info.inputChannels[ch][i]) > 0.0f)
                heardInput = true;

    ++blocks;
}

Backend expectedBackend(const Run& run)
{
    if (run.forced != Backend::Unknown)
        return run.forced;

    return eacp::Platform::hasThreads() ? Backend::AudioWorklet : Backend::WebAudio;
}

void startRun();

// What one run saw, checked and logged; then the next run.
void checkRun(void*)
{
    auto backend = devices->getBackend();
    auto blockSize = devices->getStreamBlockSize();
    devices->stop();

    auto seen = blocks.exchange(0);
    auto worklet = onTheWorklet.exchange(0);
    auto largest = largestBlock.exchange(0);

    auto expected = expectedBackend(runs[current]);
    auto onWorkletThread =
        expected == Backend::AudioWorklet && web_audio_smoke_refuses_worklets() == 0;

    auto waitedOnMicrophone = runs[current].duplex && backend == Backend::WebAudio
                              && seen == 0 && !heardInput;

    auto ok = backend == expected && worklet == (onWorkletThread ? seen : 0)
              && (expected != Backend::AudioWorklet || blockSize <= 128)
              && ((seen > 0 && largest == blockSize) || waitedOnMicrophone);

    auto entry = std::array<char, 192> {};
    std::snprintf(entry.data(),
                  entry.size(),
                  " [%s%s: %d blocks, %d on the worklet, %d of %d frames]%s%s",
                  getBackendName(backend).c_str(),
                  runs[current].duplex ? " duplex" : "",
                  seen,
                  worklet,
                  largest,
                  blockSize,
                  waitedOnMicrophone ? " (waited on the microphone)" : "",
                  ok ? "" : " <- wrong");
    summary += entry.data();
    passed = passed && ok;

    if (++current < static_cast<int>(runs.size()))
        return startRun();

    finish();
}

void startRun()
{
    const auto& run = runs[current];

    if (run.forced != forcedNow)
    {
        forcedNow = run.forced;

        if (devices->setBackend(run.forced) != Error::NoError)
            return finish(" a backend would not start");
    }

    auto config = run.duplex ? devices->getDefaultDuplexConfig()
                             : devices->getDefaultOutputConfig();

    if (run.duplex && !config.input)
        return finish(" no microphone to open");

    if (devices->start(config, onBlock) != Error::NoError)
        return finish(" a start failed");

    emscripten_set_timeout(&checkRun, 2000, nullptr);
}
} // namespace WebAudioSmoke

int main()
{
    using namespace WebAudioSmoke;

    if (eacp::Platform::hasThreads() && web_audio_smoke_refuses_worklets() == 0)
        runs.push_back(Run {Backend::WebAudio, false});

    runs.push_back(Run {});
    runs.push_back(Run {});
    runs.push_back(Run {Backend::Unknown, true});

    devices = new DeviceManager();
    startRun();
    return 0;
}
