#pragma once

#include "ASIO-Backend.h"
#include "BlockSizes.h"

#include <optional>
#include <string>

namespace MakeASound::ASIO
{

struct DriverStatus
{
    bool ok() const noexcept { return error == Error::NoError; }

    Error error = Error::NoError;

    // The driver's own words, where it gave any.
    std::string message {};
};

struct ChannelDescription
{
    std::string name;
    ASIOSampleType sampleType = ASIOSTLastEntry;
};

// In frames.
struct Latencies
{
    int input {};
    int output {};
};

struct DriverCapabilities
{
    std::string name;
    int version {};

    Vector<ChannelDescription> inputs;
    Vector<ChannelDescription> outputs;

    // 0 when the driver has no clock to tell it from.
    double currentSampleRate {};
    Vector<int> sampleRates;

    BufferSizes bufferSizes;

    // Empty for a driver that only answers once its buffers exist.
    std::optional<Latencies> latencies;
};

struct CapabilitiesResult
{
    DriverStatus status {};
    DriverCapabilities capabilities {};
};

// These call the driver, so only on the thread that created it.
std::string getDriverErrorMessage(IASIO& driver);
double readCurrentSampleRate(IASIO& driver);
ASIOError readBufferSizes(IASIO& driver, BufferSizes& out);
CapabilitiesResult readCapabilities(IASIO& driver);

} // namespace MakeASound::ASIO
