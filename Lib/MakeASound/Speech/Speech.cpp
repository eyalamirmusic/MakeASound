#include "SpeechPlatform.h"

#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/Threads/EventLoop.h>

#include <algorithm>
#include <cmath>

// The rules Speech.h promises, kept here for every backend: a backend reports from
// any thread through Detail::SessionEvents, and the Recognizer moves each report to
// the main thread and drops the ones from a session that is no longer current.

namespace MakeASound::Speech
{
namespace
{
int getRestrictiveness(Authorization status) noexcept
{
    switch (status)
    {
        case Authorization::Authorized:
            return 0;
        case Authorization::NotDetermined:
            return 1;
        case Authorization::Denied:
            return 2;
        case Authorization::Restricted:
            return 3;
        case Authorization::Unsupported:
            return 4;
    }

    return 4;
}
} // namespace

Authorization Detail::combine(Authorization first, Authorization second) noexcept
{
    return getRestrictiveness(first) >= getRestrictiveness(second) ? first : second;
}

std::string Detail::toLanguageTag(std::string locale)
{
    std::replace(locale.begin(), locale.end(), '_', '-');
    return locale;
}

bool Detail::isUsable(const AudioBlock& block) noexcept
{
    return block.samples != nullptr && block.numFrames > 0 && block.numChannels > 0
           && std::isfinite(block.sampleRate) && block.sampleRate > 0.0;
}

void requestAuthorization(AudioInput input, AuthorizationCallback onResult)
{
    auto answer = [onResult](Authorization status)
    { eacp::Threads::callAsync([onResult, status] { onResult(status); }); };

    eacp::Threads::callAsync(
        [input, answer]
        {
            if (eacp::Apps::getAppEnvironment().headless)
            {
                answer(getAuthorizationStatus(input));
                return;
            }

            Detail::requestAuthorizationNative(input, answer);
        });
}

// What a session's events reach the Recognizer through: the owner until it is
// destroyed, and which of its sessions is the current one. Only touched on the
// main thread.
struct Recognizer::Shared
{
    Recognizer* owner = nullptr;
    std::uint64_t generation = 0;
};

Recognizer::Recognizer()
    : Recognizer(Detail::getNativeSessions())
{
}

Recognizer::Recognizer(Detail::SessionFactory factoryToUse)
    : factory(std::move(factoryToUse))
    , shared(std::make_shared<Shared>())
{
    shared->owner = this;
}

Recognizer::~Recognizer()
{
    shared->owner = nullptr;
    endSession();
}

bool Recognizer::start(const RecognitionOptions& options)
{
    if (running)
        return false;

    running = true;

    auto state = shared;
    auto generation = ++state->generation;

    auto isCurrent = [state, generation]
    {
        auto* owner = state->owner;
        return owner != nullptr && state->generation == generation && owner->running;
    };

    auto events = Detail::SessionEvents {};

    events.transcript = [state, isCurrent](Transcript transcript)
    {
        eacp::Threads::callAsync(
            [state, isCurrent, transcript = std::move(transcript)]
            {
                if (isCurrent())
                    state->owner->onTranscript(transcript);
            });
    };

    events.finished = [state, isCurrent](std::optional<Error> error)
    {
        eacp::Threads::callAsync(
            [state, isCurrent, error = std::move(error)]
            {
                if (isCurrent())
                    state->owner->finish(error);
            });
    };

    auto created = factory(options, std::move(events));

    auto lock = eacp::Threads::ScopedLock {sessionLock};
    session = std::move(created);
    return true;
}

void Recognizer::stop()
{
    if (!running)
        return;

    auto lock = eacp::Threads::ScopedLock {sessionLock};

    if (session != nullptr)
        session->stop();
}

void Recognizer::cancel()
{
    if (!running)
        return;

    running = false;
    ++shared->generation;
    endSession();
}

bool Recognizer::isRunning() const noexcept
{
    return running;
}

void Recognizer::appendAudio(const float* samples,
                             int numFrames,
                             int numChannels,
                             double sampleRate)
{
    auto block = Detail::AudioBlock {samples, numFrames, numChannels, sampleRate};

    if (!Detail::isUsable(block))
        return;

    auto lock = eacp::Threads::ScopedLock {sessionLock};

    if (session != nullptr)
        session->appendAudio(block);
}

void Recognizer::finish(std::optional<Error> error)
{
    running = false;
    ++shared->generation;
    endSession();

    // onError may destroy the Recognizer; the shared state says whether it did.
    auto state = shared;

    if (error)
        onError(*error);

    if (state->owner == this)
        onEnded();
}

// The session is destroyed outside the lock, so its teardown (which may stop a
// stream) never waits on a thread that is appending audio.
void Recognizer::endSession()
{
    auto ended = OwningPointer<Detail::Session> {};

    {
        auto lock = eacp::Threads::ScopedLock {sessionLock};
        ended = std::move(session);
    }
}
} // namespace MakeASound::Speech
