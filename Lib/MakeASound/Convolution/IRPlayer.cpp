#include "IRPlayer.h"

#include "../Realtime/MessageThreadPtr.h"

#include <eacp/Core/Platform/Platform.h>
#include <eacp/Core/Utils/Time.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace MakeASound::Convolution
{
namespace
{
constexpr auto deliveryRetryMs = 20;

// Releases the lock and keeps the flag set for as long as it lives.
class UnlockedBuildScope
{
public:
    UnlockedBuildScope(eacp::Threads::ScopedLock& lockToRelease,
                       bool& flagToSet,
                       eacp::Threads::ConditionVariable& wakeToNotify)
        : lock(lockToRelease)
        , flag(flagToSet)
        , wake(wakeToNotify)
    {
        flag = true;
        lock.unlock();
    }

    ~UnlockedBuildScope()
    {
        lock.lock();
        flag = false;
        wake.notifyAll();
    }

    UnlockedBuildScope(const UnlockedBuildScope&) = delete;
    UnlockedBuildScope& operator=(const UnlockedBuildScope&) = delete;

private:
    eacp::Threads::ScopedLock& lock;
    bool& flag;
    eacp::Threads::ConditionVariable& wake;
};
} // namespace

bool IRPlayer::Settings::isPlayable() const noexcept
{
    return std::isfinite(sampleRate) && sampleRate > 0.0 && maxBlockSize > 0
           && numInputs > 0 && numOutputs > 0;
}

bool IRPlayer::ResampledResponse::isFor(const SourcePtr& sourceToUse,
                                        double rate) const noexcept
{
    return samples != nullptr && source == sourceToUse && sampleRate == rate;
}

IRPlayer::IRPlayer(const IRPlayerOptions& optionsToUse)
    : options(optionsToUse)
    , worker({.name = "MakeASound IRPlayer"})
{
    if (eacp::Platform::hasThreads())
        worker.start([this] { runWorker(); });
}

IRPlayer::~IRPlayer()
{
    auto lock = Lock(mutex);
    stopping = true;
    ++generation;
    lock.unlock();

    workerWake.notifyAll();
    worker.join();
}

bool IRPlayer::load(const FilePath& path)
{
    auto audio = Files::loadAudioFile(path, options.response.maxSeconds);
    return audio && load(*audio);
}

bool IRPlayer::load(Span<const std::uint8_t> bytes)
{
    auto audio = Files::loadAudioFile(bytes, options.response.maxSeconds);
    return audio && load(*audio);
}

bool IRPlayer::load(const Files::LoadedAudio& audio)
{
    auto loaded = ImpulseResponse::create(audio, options.response);

    if (loaded == nullptr)
        return false;

    auto lock = Lock(mutex);
    replaceSource(std::move(loaded), lock);
    return true;
}

void IRPlayer::clear()
{
    auto lock = Lock(mutex);
    replaceSource(nullptr, lock);
}

void IRPlayer::prepare(double sampleRate,
                       int maxBlockSize,
                       int numInputs,
                       int numOutputs)
{
    auto oneAtATime = Lock(prepareMutex);
    auto newSettings = Settings {sampleRate, maxBlockSize, numInputs, numOutputs};
    auto lock = Lock(mutex);

    if (settings == newSettings && sourceIsPublished)
    {
        auto newest = publisher.getNewest();
        publisher.replaceAll(newest);
        lock.unlock();
        startWith(newest, newSettings);
        return;
    }

    settings = newSettings;
    sourceIsPublished = false;
    buildRequested = false;
    ++generation;
    publisher.replaceAll(nullptr);

    auto build = describeBuild();

    try
    {
        auto scope = UnlockedBuildScope {lock, preparing, workerWake};
        startWith(nullptr, newSettings);
        resampleSource(build);
        makeConvolver(build);
        startWith(build.convolver, newSettings);
    }
    catch (...)
    {
        setTailAndNotify({});
        throw;
    }

    publisher.replaceAll(build.convolver);
    recordPublished(build);
}

void IRPlayer::process(const Buffer& input, Buffer& output) noexcept
{
    auto numSamples = output.getNumSamples();

    if (blockSize <= 0 || input.getNumSamples() != numSamples)
    {
        output.clear();
        return;
    }

    for (auto start = 0; start < numSamples; start += blockSize)
    {
        auto length = std::min(blockSize, numSamples - start);
        auto inputBlock = ReadOnlyBuffer {input.getChannelPointers(),
                                          input.getNumChannels(),
                                          length,
                                          input.getStartSample() + start};
        auto outputBlock = output.getSubBuffer(start, length);

        takeNewestUnlessFading();
        crossfade.process(inputBlock, outputBlock);
    }
}

void IRPlayer::reset() noexcept
{
    crossfade.reset();
}

bool IRPlayer::isBuilding() const
{
    auto lock = Lock(mutex);
    return settings.isPlayable() && !sourceIsPublished
           && (preparing || buildRequested || buildingOnRequest);
}

std::optional<ImpulseResponseInfo> IRPlayer::getInfo() const
{
    auto lock = Lock(mutex);

    if (source == nullptr)
        return std::nullopt;

    return source->getInfo();
}

void IRPlayer::resampleSource(Build& build)
{
    auto rate = build.settings.sampleRate;

    if (build.source == nullptr || build.resampled.isFor(build.source, rate))
        return;

    auto samples = std::make_shared<const Buffer>(build.source->resampledTo(rate));
    build.resampled = {build.source, rate, std::move(samples)};
}

void IRPlayer::makeConvolver(Build& build)
{
    if (build.source == nullptr)
        return;

    build.convolver = makeMessageThreadPtr<DSP::MultiChannelConvolver>(
        *build.resampled.samples,
        build.settings.numInputs,
        build.settings.numOutputs,
        build.settings.maxBlockSize);
}

void IRPlayer::replaceSource(SourcePtr newSource, Lock& lock)
{
    source = std::move(newSource);
    requestSource(lock);
}

void IRPlayer::requestSource(Lock& lock)
{
    ++generation;
    sourceIsPublished = false;
    buildRequested = false;
    lastResampled = {};

    if (!settings.isPlayable())
        return;

    if (source == nullptr && !preparing)
    {
        auto silence = describeBuild();
        publisher.publish(nullptr);
        recordPublished(silence);
    }
    else
    {
        buildRequested = true;
    }

    workerWake.notifyAll();

    if (!eacp::Platform::hasThreads())
        runRequestedBuild(lock);
}

IRPlayer::Build IRPlayer::describeBuild() const
{
    auto build = Build {};
    build.source = settings.isPlayable() ? source : nullptr;
    build.settings = settings;
    build.generation = generation;

    if (lastResampled.isFor(build.source, settings.sampleRate))
        build.resampled = lastResampled;

    return build;
}

void IRPlayer::recordPublished(Build& build)
{
    setTailAndNotify(build);

    if (build.generation != generation)
        return;

    sourceIsPublished = true;
    lastResampled = std::move(build.resampled);
}

void IRPlayer::setTailAndNotify(const Build& build) noexcept
{
    auto isSilent = build.convolver == nullptr;
    tailLength = isSilent ? 0 : build.convolver->getLengthInSamples();
    tailSeconds = isSilent ? 0.0 : build.source->getInfo().getSecondsUsed();
    notifier.post();
}

void IRPlayer::runRequestedBuild(Lock& lock)
{
    if (preparing || !std::exchange(buildRequested, false))
        return;

    auto build = describeBuild();

    if (!buildUnlocked(build, lock))
        return;

    publisher.publish(build.convolver);
    recordPublished(build);
}

bool IRPlayer::buildUnlocked(Build& build, Lock& lock)
{
    try
    {
        {
            auto scope = UnlockedBuildScope {lock, buildingOnRequest, workerWake};
            resampleSource(build);
        }

        if (build.generation != generation)
            return false;

        {
            auto scope = UnlockedBuildScope {lock, buildingOnRequest, workerWake};
            makeConvolver(build);
        }

        return build.generation == generation;
    }
    catch (...)
    {
        return false;
    }
}

void IRPlayer::runWorker()
{
    auto lock = Lock(mutex);

    while (!stopping)
    {
        auto hasBuildToRun = [this]
        { return stopping || (buildRequested && !preparing); };

        if (publisher.hasUndelivered())
            workerWake.waitFor(
                lock, eacp::Time::MS {deliveryRetryMs}, hasBuildToRun);
        else
            workerWake.wait(
                lock, [&] { return hasBuildToRun() || publisher.hasUndelivered(); });

        runRequestedBuild(lock);
        publisher.retry();
    }
}

void IRPlayer::startWith(const ConvolverPtr& convolver, const Settings& newSettings)
{
    auto isPlayable = newSettings.isPlayable();
    auto newBlockSize = isPlayable ? newSettings.maxBlockSize : 0;
    auto fadeSamples =
        isPlayable ? std::lround(options.fadeSeconds * newSettings.sampleRate) : 0;

    blockSize = 0;
    crossfade.prepare(convolver,
                      newSettings.numOutputs,
                      newBlockSize,
                      static_cast<int>(fadeSamples));
    blockSize = newBlockSize;
}

void IRPlayer::takeNewestUnlessFading() noexcept
{
    if (!crossfade.isFading())
        crossfade.fadeTo(publisher.pull());
}

} // namespace MakeASound::Convolution
