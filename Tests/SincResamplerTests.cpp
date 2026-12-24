// The resampler has no delay and a known output grid, so the right answer is the
// same analytic signal evaluated at the target rate. To cover another ratio, add it
// to accuracyRates.

#include <MakeASound/DSP/MakeASoundDSP.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <source_location>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace SincResamplerTests
{
using namespace nano;

using MakeASound::Buffer;
using MakeASound::ConstChannel;
using MakeASound::DSP::resample;
using MakeASound::DSP::SincQuality;
using MakeASound::DSP::SincResampler;

namespace
{
struct Rates
{
    double source = 0.0;
    double target = 0.0;
};

constexpr Rates accuracyRates[] = {
    {44100, 48000},
    {48000, 44100},
    {44100, 44800},
    {44800, 44100},
    {44100, 88200},
    {88200, 44100},
    {44100, 96000},
    {96000, 44100},
    {16000, 48000},
    {48000, 16000},
    {44100, 11025},
    {44100, 48001},
    {48001, 44100},
    {44100, 44099},
    {44100, 62366.8},
};

struct Preset
{
    std::string_view name;
    SincQuality quality;
    double passbandFraction = 0.0;
    double maxErrorDecibels = 0.0;
};

const auto fast = Preset {"fast", SincQuality::fast(), 0.33, -74.0};
const auto balanced = Preset {"balanced", SincQuality::balanced(), 0.37, -101.0};
const auto high = Preset {"high", SincQuality::high(), 0.40, -111.0};
const auto best = Preset {"best", SincQuality::best(), 0.44, -134.0};

constexpr auto maxDriftErrorDecibels = -117.0;
constexpr auto maxRoundTripErrorDecibels = -119.0;
constexpr auto maxRemovedToneDecibels = -112.0;

constexpr auto signalSeconds = 0.3;

struct Tone
{
    double frequency = 0.0;
    double amplitude = 0.0;
    double phase = 0.0;
};

using Tones = std::vector<Tone>;

struct FrameRange
{
    int start = 0;
    int end = 0;
};

double evaluate(const Tones& tones, double seconds)
{
    auto sum = 0.0;

    for (const auto& tone: tones)
    {
        auto angle = 2.0 * std::numbers::pi * tone.frequency * seconds + tone.phase;
        sum += tone.amplitude * std::sin(angle);
    }

    return sum;
}

int framesIn(double seconds, double rate)
{
    return static_cast<int>(std::ceil(seconds * rate));
}

Buffer makeWave(const std::vector<Tones>& channels, double rate, int numFrames)
{
    auto wave = Buffer {static_cast<int>(channels.size()), numFrames};

    for (auto channel = 0; channel < wave.getNumChannels(); ++channel)
    {
        auto samples = wave[channel];

        for (auto frame = 0; frame < numFrames; ++frame)
            samples[frame] =
                static_cast<float>(evaluate(channels[channel], frame / rate));
    }

    return wave;
}

Buffer makeWave(const Tones& tones, double rate, double seconds = signalSeconds)
{
    return makeWave(std::vector<Tones> {tones}, rate, framesIn(seconds, rate));
}

double lowerRate(const Rates& rates)
{
    return std::min(rates.source, rates.target);
}

// Where the silence assumed beyond the ends still shapes the output.
double edgeSeconds(const Rates& rates, const SincQuality& quality)
{
    return 2.0 * quality.zeroCrossings / lowerRate(rates) + 64.0 / rates.source;
}

FrameRange interiorOf(const Buffer& wave, double rate, double secondsAtEachEnd)
{
    auto edge = framesIn(secondsAtEachEnd, rate);
    return {edge, wave.getNumSamples() - edge};
}

double errorDecibels(ConstChannel output,
                     const Tones& tones,
                     double rate,
                     const FrameRange& range)
{
    auto errorEnergy = 0.0;
    auto idealEnergy = 0.0;

    for (auto frame = range.start; frame < range.end; ++frame)
    {
        auto ideal = evaluate(tones, frame / rate);
        auto error = output[frame] - ideal;
        errorEnergy += error * error;
        idealEnergy += ideal * ideal;
    }

    return 10.0 * std::log10(errorEnergy / idealEnergy);
}

double
    levelDecibels(ConstChannel output, double referenceRms, const FrameRange& range)
{
    auto energy = 0.0;

    for (auto frame = range.start; frame < range.end; ++frame)
        energy += static_cast<double>(output[frame]) * output[frame];

    auto meanSquare = energy / (range.end - range.start);
    return 10.0 * std::log10(meanSquare / (referenceRms * referenceRms));
}

double conversionErrorDecibels(const Tones& input,
                               const Tones& expected,
                               const Rates& rates,
                               const SincQuality& quality)
{
    auto source = makeWave(input, rates.source);
    auto output = resample(source, rates.source, rates.target, quality);
    auto range = interiorOf(output, rates.target, edgeSeconds(rates, quality));

    return errorDecibels(output[0], expected, rates.target, range);
}

double passbandLimit(const Rates& rates, const Preset& preset)
{
    return preset.passbandFraction * lowerRate(rates);
}

Tones makeMultitone(double highestFrequency)
{
    return {{50.0, 0.2, 0.3},
            {0.0713 * highestFrequency, 0.25, 1.1},
            {0.2391 * highestFrequency, 0.15, 2.3},
            {0.6173 * highestFrequency, 0.15, 4.0},
            {highestFrequency, 0.15, 5.2}};
}

std::string describe(const Rates& rates)
{
    auto text = std::ostringstream {};
    text << rates.source << "to" << rates.target;
    return text.str();
}

std::string describe(double frequency, const Rates& rates)
{
    auto text = std::ostringstream {};
    text << frequency << " Hz, " << describe(rates);
    return text.str();
}

void checkBelow(double decibels,
                double limit,
                const std::string& subject,
                std::source_location location = std::source_location::current())
{
    auto text = std::ostringstream {};
    text << subject << ": " << decibels << " dB, limit " << limit << " dB";
    check(decibels < limit, text.str(), location);
}

void checkMultitone(const Rates& rates, const Preset& preset)
{
    auto tones = makeMultitone(passbandLimit(rates, preset));
    auto error = conversionErrorDecibels(tones, tones, rates, preset.quality);
    checkBelow(error, preset.maxErrorDecibels, describe(rates));
}

bool isIntegral(double rate)
{
    return rate == std::floor(rate);
}

std::int64_t exactOutputFrames(int numSourceFrames, const Rates& rates)
{
    auto source = static_cast<std::int64_t>(rates.source);
    auto target = static_cast<std::int64_t>(rates.target);
    return (numSourceFrames * target + source - 1) / source;
}

bool isExpectedLength(int numFrames, int numSourceFrames, const Rates& rates)
{
    if (isIntegral(rates.source) && isIntegral(rates.target))
        return numFrames == exactOutputFrames(numSourceFrames, rates);

    auto expected = std::ceil(numSourceFrames * rates.target / rates.source);
    return std::abs(numFrames - expected) <= 1.0;
}

void checkLengths(const Rates& rates)
{
    auto resampler = SincResampler {rates.source, rates.target};

    for (auto numSourceFrames: {0, 1, 2, 147, 1000, 44100, 441001})
    {
        auto subject =
            std::to_string(numSourceFrames) + " frames, " + describe(rates);
        auto numFrames = resampler.getNumOutputFrames(numSourceFrames);
        check(isExpectedLength(numFrames, numSourceFrames, rates), subject);

        auto source = Buffer {2, numSourceFrames};
        auto output = resample(source, rates.source, rates.target);
        check(output.getNumSamples() == numFrames, subject);
        check(output.getNumChannels() == 2, subject);
    }
}

bool areIdentical(ConstChannel first, ConstChannel second)
{
    return std::equal(first.begin(), first.end(), second.begin(), second.end());
}

bool isSilent(ConstChannel samples)
{
    return std::all_of(
        samples.begin(), samples.end(), [](float sample) { return sample == 0.f; });
}

constexpr Rates shapeRates[] = {{44100, 48000}, {48000, 16000}, {44100, 48001}};

const auto threeChannels = std::vector<Tones> {
    {{440.0, 0.5, 0.2}}, {{1234.5, 0.4, 1.0}}, {{3021.0, 0.3, 2.0}}};

constexpr auto numShapeFrames = 4000;

bool registerMultitoneCases()
{
    for (const auto& rates: accuracyRates)
        test("SincResampler/multitone/" + describe(rates),
             [rates] { checkMultitone(rates, high); });

    return true;
}

bool registerSingleToneCases()
{
    for (auto rates: {Rates {44100, 44800}, {48000, 44100}, {44100, 48001}})
        test("SincResampler/singleTones/" + describe(rates),
             [rates]
             {
                 auto limit = passbandLimit(rates, high);

                 for (auto frequency:
                      {20.0, 1000.0, 5000.0, 10000.0, 15000.0, limit})
                 {
                     auto tones = Tones {{frequency, 0.5, 0.7}};
                     auto error =
                         conversionErrorDecibels(tones, tones, rates, high.quality);
                     checkBelow(
                         error, high.maxErrorDecibels, describe(frequency, rates));
                 }
             });

    return true;
}

bool registerPresetCases()
{
    for (const auto* preset: {&fast, &balanced, &high, &best})
        test("SincResampler/preset/" + std::string {preset->name},
             [preset]
             {
                 for (auto rates: {Rates {44100, 48000},
                                   {48000, 44100},
                                   {44100, 48001},
                                   {48001, 44100}})
                     checkMultitone(rates, *preset);
             });

    return true;
}

struct RemovedTone
{
    Rates rates;
    double frequency = 0.0;
};

constexpr RemovedTone removedTones[] = {{{48000, 44100}, 23000},
                                        {{96000, 44100}, 30000},
                                        {{48000, 16000}, 12000},
                                        {{48001, 44100}, 23000}};

void checkToneIsRemoved(const RemovedTone& removed)
{
    constexpr auto amplitude = 0.5;

    auto rates = removed.rates;
    auto source =
        makeWave(Tones {{removed.frequency, amplitude, 0.7}}, rates.source);
    auto output = resample(source, rates.source, rates.target);
    auto range = interiorOf(output, rates.target, edgeSeconds(rates, high.quality));
    check(range.end > range.start);

    auto level = levelDecibels(output[0], amplitude / std::numbers::sqrt2, range);
    checkBelow(level, maxRemovedToneDecibels, describe(removed.frequency, rates));
}

bool registerRemovedToneCases()
{
    for (const auto& removed: removedTones)
        test("SincResampler/removesTonesAboveNyquist/" + describe(removed.rates),
             [removed] { checkToneIsRemoved(removed); });

    return true;
}

bool registerDriftCases()
{
    for (auto rates: {Rates {44100, 48000}, {44100, 48001}})
        test("SincResampler/longWaveDoesNotDrift/" + describe(rates),
             [rates]
             {
                 auto tones = Tones {{997.0, 0.4, 0.3},
                                     {passbandLimit(rates, high), 0.4, 1.9}};
                 auto source = makeWave(tones, rates.source, 60.0);
                 auto output = resample(source, rates.source, rates.target);

                 auto range = interiorOf(
                     output, rates.target, edgeSeconds(rates, high.quality));
                 range.start = range.end - framesIn(0.1, rates.target);

                 auto error = errorDecibels(output[0], tones, rates.target, range);
                 checkBelow(error, maxDriftErrorDecibels, describe(rates));
             });

    return true;
}

bool registerRoundTripCases()
{
    for (auto rates: {Rates {44100, 48000}, {44100, 44800}})
        test("SincResampler/roundTrip/" + describe(rates),
             [rates]
             {
                 auto tones = makeMultitone(passbandLimit(rates, high));
                 auto source = makeWave(tones, rates.source);
                 auto converted = resample(source, rates.source, rates.target);
                 auto returned = resample(converted, rates.target, rates.source);

                 auto back = Rates {rates.target, rates.source};
                 auto edge = edgeSeconds(rates, high.quality)
                             + edgeSeconds(back, high.quality);
                 auto range = interiorOf(returned, rates.source, edge);

                 auto error = errorDecibels(returned[0], tones, rates.source, range);
                 checkBelow(error, maxRoundTripErrorDecibels, describe(rates));
             });

    return true;
}

bool registerLengthCases()
{
    for (const auto& rates: accuracyRates)
        test("SincResampler/length/" + describe(rates),
             [rates] { checkLengths(rates); });

    return true;
}

auto multitoneCases = registerMultitoneCases();
auto singleToneCases = registerSingleToneCases();
auto presetCases = registerPresetCases();
auto removedToneCases = registerRemovedToneCases();
auto driftCases = registerDriftCases();
auto roundTripCases = registerRoundTripCases();
auto lengthCases = registerLengthCases();

auto tConstant = test("SincResampler/constantKeepsItsLevel") = []
{
    auto constant = Tones {{0.0, 0.5, 0.5 * std::numbers::pi}};

    for (const auto& rates: accuracyRates)
    {
        auto error =
            conversionErrorDecibels(constant, constant, rates, high.quality);
        checkBelow(error, high.maxErrorDecibels, describe(rates));
    }
};

auto tRemovedBesideKept = test("SincResampler/removedToneLeavesTheOthersIntact") = []
{
    for (const auto& removed: removedTones)
    {
        auto kept = Tones {{1000.0, 0.4, 0.3}};
        auto both = Tones {kept[0], {removed.frequency, 0.4, 1.3}};
        auto error =
            conversionErrorDecibels(both, kept, removed.rates, high.quality);
        checkBelow(error, high.maxErrorDecibels, describe(removed.rates));
    }
};

auto tEmpty = test("SincResampler/emptySourceGivesAnEmptyBuffer") = []
{
    check(resample(Buffer {}, 44100, 48000).isEmpty());

    auto output = resample(Buffer {2, 0}, 44100, 48000);
    check(output.isEmpty());
    check(output.getNumChannels() == 2);
};

auto tShort = test("SincResampler/sourceShorterThanTheKernelStaysBounded") = []
{
    constexpr auto numFrames = 10;
    constexpr auto bound = 1.0f;

    for (const auto& rates: shapeRates)
    {
        auto tones = std::vector<Tones> {{{1000.0, 0.5, 0.7}}};
        auto source = makeWave(tones, rates.source, numFrames);
        auto output = resample(source, rates.source, rates.target);

        check(output.getNumSamples() == exactOutputFrames(numFrames, rates),
              describe(rates));
        check(!isSilent(output[0]), describe(rates));

        for (auto sample: output[0])
            check(std::isfinite(sample) && std::abs(sample) < bound,
                  describe(rates));
    }
};

auto tChannels = test("SincResampler/channelsMatchTheirMonoConversions") = []
{
    for (const auto& rates: shapeRates)
    {
        auto source = makeWave(threeChannels, rates.source, numShapeFrames);
        auto output = resample(source, rates.source, rates.target);
        check(output.getNumChannels() == 3);

        for (auto channel = 0; channel < output.getNumChannels(); ++channel)
        {
            auto mono = resample(
                source.getSingleChannel(channel), rates.source, rates.target);
            check(areIdentical(output[channel], mono[0]), describe(rates));
        }
    }
};

auto tPreallocated = test("SincResampler/preallocatedTargetMatchesFreeFunction") = []
{
    for (const auto& rates: shapeRates)
    {
        auto source = makeWave(threeChannels, rates.source, numShapeFrames);
        auto expected = resample(source, rates.source, rates.target);

        auto resampler = SincResampler {rates.source, rates.target};
        auto target = Buffer {3, resampler.getNumOutputFrames(numShapeFrames)};
        target.fill(1.f);
        resampler.resample(source, target);

        for (auto channel = 0; channel < target.getNumChannels(); ++channel)
            check(areIdentical(target[channel], expected[channel]), describe(rates));
    }
};

auto tLongTarget = test("SincResampler/targetPastTheSourceEndsInSilence") = []
{
    for (const auto& rates: shapeRates)
    {
        auto source = makeWave(threeChannels, rates.source, numShapeFrames);
        auto resampler = SincResampler {rates.source, rates.target};
        auto reach = framesIn(edgeSeconds(rates, high.quality), rates.target);
        auto silenceStart = resampler.getNumOutputFrames(numShapeFrames) + reach;

        auto target = Buffer {3, silenceStart + 500};
        target.fill(1.f);
        resampler.resample(source, target);

        for (auto channel: target.getSubBuffer(silenceStart))
            check(isSilent(channel), describe(rates));
    }
};

auto tExtraChannels = test("SincResampler/extraTargetChannelsAreCleared") = []
{
    for (const auto& rates: shapeRates)
    {
        auto source = makeWave(threeChannels, rates.source, numShapeFrames);
        auto resampler = SincResampler {rates.source, rates.target};

        auto target = Buffer {5, resampler.getNumOutputFrames(numShapeFrames)};
        target.fill(1.f);
        resampler.resample(source, target);

        check(!isSilent(target[2]), describe(rates));
        check(isSilent(target[3]), describe(rates));
        check(isSilent(target[4]), describe(rates));
    }
};

auto tEqualRates = test("SincResampler/equalRatesCopyTheSource") = []
{
    auto source = makeWave(threeChannels, 44100, numShapeFrames);
    auto output = resample(source, 44100, 44100);
    check(output.getNumChannels() == 3);

    for (auto channel = 0; channel < output.getNumChannels(); ++channel)
        check(areIdentical(output[channel], source[channel]));
};
} // namespace
} // namespace SincResamplerTests
