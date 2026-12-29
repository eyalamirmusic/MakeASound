#pragma once

#include "ChangeNotifier.h"
#include "CrossfadingConvolver.h"
#include "ImpulseResponse.h"

#include <eacp/Core/Threads/Mutex.h>
#include <eacp/Core/Threads/Thread.h>

#include <atomic>
#include <memory>
#include <optional>

namespace MakeASound::Convolution
{

struct IRPlayerOptions
{
    ImpulseResponseOptions response {};
    double fadeSeconds = 0.03;

    // Message thread, never from inside load(), clear() or prepare(): the response in
    // use, or its rate, has changed. Quick changes may share a call. It may load again
    // or destroy the player. None starts after the player is destroyed; destroy it on
    // the message thread for none to be running either.
    eacp::Callback onResponseChanged;
};

// Convolves with an impulse response that can be replaced while audio runs. A new
// one is resampled on the player's only worker thread, then crossfaded in.
class IRPlayer
{
public:
    explicit IRPlayer(const IRPlayerOptions& optionsToUse = {});

    // Waits for the worker to finish the step it is in, never for another thread.
    ~IRPlayer();

    IRPlayer(const IRPlayer&) = delete;
    IRPlayer& operator=(const IRPlayer&) = delete;

    // Any thread but the audio one. They decode before returning; false when there
    // is nothing usable, and the response in use then stays.
    bool load(const FilePath& path);
    bool load(Span<const std::uint8_t> bytes);
    bool load(const Files::LoadedAudio& audio);
    void clear();

    // Any thread but the audio one, never during process() or reset(). Builds before
    // returning, so that the next process() has the response at these settings. When
    // that throws, as without memory, it is silent until a later load or prepare().
    void prepare(double sampleRate, int maxBlockSize, int numInputs, int numOutputs);

    // Audio thread. Writes the wet signal alone, without latency, for calls of any
    // length. An output may be the input of the same index. Silent on a size
    // mismatch, or with fewer channels than prepared for.
    void process(const Buffer& input, Buffer& output) noexcept;

    // Audio thread, or with it stopped.
    void reset() noexcept;

    // Any thread but the audio one. A build on the worker that runs out of memory is
    // dropped, and what played before it stays.
    bool isBuilding() const;
    std::optional<ImpulseResponseInfo> getInfo() const;

    // Any thread. At the prepared rate, of the response last handed to the audio
    // thread; 0 when that is silence. It changes once prepare() has built.
    int getTailLengthInSamples() const noexcept { return tailLength.load(); }

    // The same for one response at every prepared rate.
    double getTailLengthInSeconds() const noexcept { return tailSeconds.load(); }

private:
    using SourcePtr = std::shared_ptr<const ImpulseResponse>;

    struct Settings
    {
        bool operator==(const Settings&) const noexcept = default;
        bool isPlayable() const noexcept;

        double sampleRate = 0.0;
        int maxBlockSize = 0;
        int numInputs = 0;
        int numOutputs = 0;
    };

    struct ResampledResponse
    {
        bool isFor(const SourcePtr& sourceToUse, double rate) const noexcept;

        SourcePtr source;
        double sampleRate = 0.0;
        std::shared_ptr<const Buffer> samples;
    };

    struct Build
    {
        SourcePtr source;
        Settings settings;
        int generation = 0;
        ResampledResponse resampled;
        ConvolverPtr convolver;
    };

    using Lock = eacp::Threads::ScopedLock;

    static void resampleSource(Build& build);
    static void makeConvolver(Build& build);

    // With the lock held. runRequestedBuild() releases it while it builds.
    void replaceSource(SourcePtr newSource, Lock& lock);
    void requestSource(Lock& lock);
    Build describeBuild() const;
    void recordPublished(Build& build);
    void setTailAndNotify(const Build& build) noexcept;
    void runRequestedBuild(Lock& lock);

    // False when it threw or a newer request replaced it.
    bool buildUnlocked(Build& build, Lock& lock);

    void runWorker();
    void startWith(const ConvolverPtr& convolver, const Settings& newSettings);
    void takeNewestUnlessFading() noexcept;

    const IRPlayerOptions options;

    eacp::Threads::Mutex prepareMutex;

    // Guards all down to the publisher, whose pull() is the audio thread's.
    mutable eacp::Threads::Mutex mutex;
    eacp::Threads::ConditionVariable workerWake;
    SourcePtr source;
    Settings settings;
    ResampledResponse lastResampled;
    int generation = 0;
    bool sourceIsPublished = false;
    bool buildRequested = false;
    bool preparing = false;
    bool buildingOnRequest = false;
    bool stopping = false;
    ConvolverPublisher publisher;
    ChangeNotifier notifier {options.onResponseChanged};

    std::atomic<int> tailLength {0};
    std::atomic<double> tailSeconds {0.0};

    // The audio thread's, or prepare()'s while that is stopped.
    CrossfadingConvolver crossfade;
    int blockSize = 0;

    eacp::Threads::Thread worker;
};

} // namespace MakeASound::Convolution
