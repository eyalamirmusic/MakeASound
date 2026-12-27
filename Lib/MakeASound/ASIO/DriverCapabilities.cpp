#include "DriverCapabilities.h"
#include "../Devices/StandardSampleRates.h"

#include <array>

namespace MakeASound::ASIO
{
namespace
{
// Beyond the 32 and 124 the SDK allows, for drivers that write past them.
using DriverText = std::array<char, 1024>;

std::string toString(DriverText& text)
{
    text.back() = '\0';
    return fromDriverText(text.data());
}

std::string getDriverName(IASIO& driver)
{
    auto text = DriverText {};
    driver.getDriverName(text.data());
    return toString(text);
}

ASIOError readChannels(IASIO& driver,
                       bool input,
                       long count,
                       Vector<ChannelDescription>& out)
{
    for (auto channel = 0L; channel < count; ++channel)
    {
        auto info = ASIOChannelInfo {};
        info.channel = channel;
        info.isInput = input ? ASIOTrue : ASIOFalse;

        if (auto result = driver.getChannelInfo(&info); result != ASE_OK)
            return result;

        info.name[sizeof(info.name) - 1] = '\0';
        out.add(ChannelDescription {.name = fromDriverText(info.name),
                                    .sampleType = info.type});
    }

    return ASE_OK;
}

ASIOError readAllChannels(IASIO& driver, DriverCapabilities& out)
{
    auto numInputs = 0L;
    auto numOutputs = 0L;

    if (auto result = driver.getChannels(&numInputs, &numOutputs); result != ASE_OK)
        return result;

    if (auto result = readChannels(driver, true, numInputs, out.inputs);
        result != ASE_OK)
        return result;

    return readChannels(driver, false, numOutputs, out.outputs);
}

Vector<int> readSampleRates(IASIO& driver)
{
    auto rates = Vector<int> {};

    for (auto rate: standardSampleRates)
        if (driver.canSampleRate(rate) == ASE_OK)
            rates.add(rate);

    return rates;
}

std::optional<Latencies> readLatencies(IASIO& driver)
{
    auto input = 0L;
    auto output = 0L;

    if (driver.getLatencies(&input, &output) != ASE_OK)
        return std::nullopt;

    return Latencies {.input = static_cast<int>(input),
                      .output = static_cast<int>(output)};
}

CapabilitiesResult makeFailure(IASIO& driver, ASIOError result)
{
    auto message = getDriverErrorMessage(driver);
    return {.status = {.error = getError(result), .message = message}};
}
} // namespace

std::string getDriverErrorMessage(IASIO& driver)
{
    auto text = DriverText {};
    driver.getErrorMessage(text.data());
    return toString(text);
}

double readCurrentSampleRate(IASIO& driver)
{
    auto rate = ASIOSampleRate {};
    return driver.getSampleRate(&rate) == ASE_OK ? rate : 0.0;
}

ASIOError readBufferSizes(IASIO& driver, BufferSizes& out)
{
    auto minimum = 0L;
    auto maximum = 0L;
    auto preferred = 0L;
    auto granularity = 0L;

    auto result = driver.getBufferSize(&minimum, &maximum, &preferred, &granularity);

    if (result == ASE_OK)
        out = {.minimum = static_cast<int>(minimum),
               .maximum = static_cast<int>(maximum),
               .preferred = static_cast<int>(preferred),
               .granularity = static_cast<int>(granularity)};

    return result;
}

CapabilitiesResult readCapabilities(IASIO& driver)
{
    auto result = CapabilitiesResult {};
    auto& capabilities = result.capabilities;

    capabilities.name = getDriverName(driver);
    capabilities.version = static_cast<int>(driver.getDriverVersion());

    if (auto error = readAllChannels(driver, capabilities); error != ASE_OK)
        return makeFailure(driver, error);

    if (auto error = readBufferSizes(driver, capabilities.bufferSizes);
        error != ASE_OK)
        return makeFailure(driver, error);

    capabilities.currentSampleRate = readCurrentSampleRate(driver);
    capabilities.sampleRates = readSampleRates(driver);
    capabilities.latencies = readLatencies(driver);

    return result;
}

} // namespace MakeASound::ASIO
