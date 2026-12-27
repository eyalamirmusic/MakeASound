#pragma once

#include "DriverCapabilities.h"

#include "../Audio/Buffer.h"

#include <atomic>
#include <cstdint>

namespace MakeASound::ASIO
{

struct ChannelRange
{
    int first {};
    int count {};
};

// Clamped to what the driver has, so a request may name more.
struct StreamRequest
{
    ChannelRange inputs;
    ChannelRange outputs;

    // 0 keeps the driver's own.
    int sampleRate {};
    int blockSize {};
};

// What the driver has asked for since the stream opened, until someone takes it.
struct DriverRequests
{
    void clear() noexcept;
    bool any() const noexcept;

    std::atomic<bool> reset {false};
    std::atomic<bool> latenciesChanged {false};
    std::atomic<bool> bufferSizeChange {false};
    std::atomic<bool> sampleRateChange {false};

    // The size a bufferSizeChange named; 0 for none.
    std::atomic<int> blockSize {0};
};

// The buffers and callbacks of one driver. ASIO's callbacks name no stream, so one
// stream at a time in the process: claim() it before open(), release() it after
// the driver is unloaded. Whatever takes an IASIO runs on the driver thread.
class DriverStream
{
public:
    // Referred to, and called on the driver's audio thread.
    explicit DriverStream(const Callback& callbackToUse) noexcept;
    ~DriverStream();

    DriverStream(const DriverStream&) = delete;
    DriverStream& operator=(const DriverStream&) = delete;

    // False while another stream has it.
    bool claim() noexcept;
    void release() noexcept;

    // After a failure, close() still has to follow.
    Error open(IASIO& driver,
               const DriverCapabilities& capabilities,
               const StreamRequest& request);
    Error start(IASIO& driver);

    // Waits for a callback that is running, so never from the callback.
    void close(IASIO& driver) noexcept;

    void readLatency(IASIO& driver) noexcept;

    // Any thread; 0 while closed. Latency is in frames.
    int getSampleRate() const noexcept { return sampleRate; }
    int getBlockSize() const noexcept { return blockSize; }
    int getLatency() const noexcept { return latency; }

    // On the steadyNowUs() clock; 0 before the first block since start().
    std::int64_t getLastCallbackUs() const noexcept { return lastCallbackUs; }

    // Sets AudioCallbackInfo::dirty on the next block, also of a later start().
    void markDirty() noexcept { dirty = true; }

    DriverRequests& getRequests() noexcept { return requests; }
    const DriverRequests& getRequests() const noexcept { return requests; }

private:
    struct Channel
    {
        ASIOSampleType sampleType = ASIOSTLastEntry;
        void* halves[2] {};
    };

    class ScopedCallback;

    static void bufferSwitch(long half, ASIOBool processNow) noexcept;
    static ASIOTime* bufferSwitchTimeInfo(ASIOTime* time,
                                          long half,
                                          ASIOBool processNow) noexcept;
    static void sampleRateDidChange(ASIOSampleRate rate) noexcept;
    static long
        asioMessage(long selector, long value, void* message, double* opt) noexcept;

    static ASIOCallbacks callbacks;

    Error openSampleRate(IASIO& driver, int requested);
    Error openBlockSize(IASIO& driver, int requested);
    Error openBuffers(IASIO& driver,
                      const DriverCapabilities& capabilities,
                      const StreamRequest& request);

    void process(int half) noexcept;
    long answer(long selector, long value) noexcept;

    const Callback& callback;

    Vector<Channel> inputs;
    Vector<Channel> outputs;
    Buffer inputScratch;
    Buffer outputScratch;

    std::atomic<int> sampleRate {0};
    std::atomic<int> blockSize {0};
    std::atomic<int> latency {0};

    // Set only for a driver that wants to hear when the output is written.
    IASIO* outputReadyDriver = nullptr;

    bool hasBuffers = false;
    bool started = false;
    std::atomic<bool> processing {false};

    DriverRequests requests;
    std::atomic<bool> overloaded {false};
    std::atomic<bool> dirty {false};

    // Written by the audio thread while processing.
    std::atomic<std::int64_t> lastCallbackUs {0};
    std::int64_t framesElapsed = 0;
};

} // namespace MakeASound::ASIO
