// The resampler has no delay and a known output grid, so the right answer is the
// same analytic signal evaluated at the target rate. To cover another ratio, add it
// to accuracyRates.

#include <MakeASound/DSP/MakeASoundDSP.h>
#include <MakeASound/DSP/SincKernel/SincKernel.h>

#include <ESIMD/KernelTiers.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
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

using Kernel = MakeASound::DSP::Detail::SincKernel;
using Table = MakeASound::DSP::Detail::SincTable;
using Signal = std::vector<float>;

constexpr auto marker = 7.f;
constexpr auto kernelRoundings = 4.0;

// Noise between NaNs, so that a read past either end spoils the result.
class GuardedNoise
{
public:
    GuardedNoise(int numValues, unsigned seed)
        : values(static_cast<std::size_t>(numValues + 2 * guard),
                 std::numeric_limits<float>::quiet_NaN())
    {
        auto generator = std::minstd_rand {seed + 1};
        auto last = values.end() - guard;

        for (auto value = values.begin() + guard; value != last; ++value)
            *value = static_cast<float>(generator() % 20001) / 10000.f - 1.f;
    }

    const float* data() const { return values.data() + guard; }

private:
    static constexpr auto guard = 64;

    Signal values;
};

struct NoiseTable
{
    NoiseTable(Table tableToUse, int numRows)
        : table(tableToUse)
    {
        for (auto row = 0; row < numRows; ++row)
        {
            noise.emplace_back(table.numTaps, static_cast<unsigned>(row) + 100);
            rows.push_back(noise.back().data());
        }

        table.rows = rows.data();
    }

    NoiseTable(const NoiseTable&) = delete;
    NoiseTable& operator=(const NoiseTable&) = delete;

    Table table;
    std::vector<GuardedNoise> noise;
    std::vector<const float*> rows;
};

struct ReferenceSum
{
    double value = 0.0;
    double magnitude = 0.0;
};

struct ReferencePosition
{
    std::int64_t sourceFrame = 0;
    int phase = 0;
    double blend = 0.0;
};

ReferenceSum sumTaps(const Table& table,
                     const float* source,
                     int numSourceFrames,
                     std::int64_t sourceFrame,
                     int row)
{
    auto sum = ReferenceSum {};

    for (auto tap = 0; tap < table.numTaps; ++tap)
    {
        auto index = sourceFrame + 1 - table.numTaps / 2 + tap;

        if (index >= 0 && index < numSourceFrames)
        {
            auto product = static_cast<double>(source[index]) * table.rows[row][tap];
            sum.value += product;
            sum.magnitude += std::abs(product);
        }
    }

    return sum;
}

ReferencePosition getReferencePosition(const Table& table, int targetFrame)
{
    if (table.exactPhases)
    {
        auto phases = static_cast<std::int64_t>(targetFrame) * table.phaseStep;
        return {phases / table.numPhases,
                static_cast<int>(phases % table.numPhases)};
    }

    auto position = targetFrame * table.sourceRate / table.targetRate;
    auto sourceFrame = std::floor(position);
    auto phasePosition = (position - sourceFrame) * table.numPhases;
    auto phase = std::floor(phasePosition);

    return {static_cast<std::int64_t>(sourceFrame),
            static_cast<int>(phase),
            phasePosition - phase};
}

ReferenceSum getReference(const Table& table,
                          const float* source,
                          int numSourceFrames,
                          int targetFrame)
{
    auto [sourceFrame, phase, blend] = getReferencePosition(table, targetFrame);
    auto first = sumTaps(table, source, numSourceFrames, sourceFrame, phase);

    if (table.exactPhases)
        return first;

    auto second = sumTaps(table, source, numSourceFrames, sourceFrame, phase + 1);
    return {first.value + blend * (second.value - first.value),
            first.magnitude + second.magnitude};
}

double getTargetFramesPerSourceFrame(const Table& table)
{
    if (table.exactPhases)
        return static_cast<double>(table.numPhases) / table.phaseStep;

    return table.targetRate / table.sourceRate;
}

std::string describe(const Table& table, int numSourceFrames, int targetFrame)
{
    auto text = std::ostringstream {};
    text << "frame " << targetFrame << " from " << numSourceFrames << ", "
         << table.numTaps << " taps, " << table.numPhases << " phases, "
         << getTargetFramesPerSourceFrame(table) << " times the rate";
    return text.str();
}

void checkKernel(const Kernel& kernel, const Table& table, int numSourceFrames)
{
    auto noise = GuardedNoise {numSourceFrames, 1};
    auto framesToSilence =
        (numSourceFrames + table.numTaps) * getTargetFramesPerSourceFrame(table);
    auto numTargetFrames = static_cast<int>(framesToSilence) + 3;
    auto target = Signal(static_cast<std::size_t>(numTargetFrames) + 1, marker);

    kernel.resample(
        table, noise.data(), numSourceFrames, target.data(), numTargetFrames);

    for (auto frame = 0; frame < numTargetFrames; ++frame)
    {
        auto reference = getReference(table, noise.data(), numSourceFrames, frame);
        auto error =
            std::abs(target[static_cast<std::size_t>(frame)] - reference.value);
        auto limit = kernelRoundings * std::numeric_limits<float>::epsilon()
                     * reference.magnitude;

        check(error <= limit, describe(table, numSourceFrames, frame));
    }

    check(target.back() == marker);
}

void checkEveryKernel(const Table& table, int numRows)
{
    auto noiseTable = NoiseTable {table, numRows};

    for (const auto& kernel: esimd::runnableKernels<Kernel>())
        for (auto numSourceFrames: {0, 1, 31, 32, 33, 64, 95, 161, 700})
            checkKernel(kernel, noiseTable.table, numSourceFrames);
}

constexpr int testedTapCounts[] = {32, 64, 96, 160};

auto tKernelCount = test("SincResampler/avx2KernelIsRunnableWhereSupported") = []
{
    auto hasAvx2Kernel =
        MAKEASOUND_HAS_AVX2_SINC_KERNEL != 0 && esimd::cpu::hasAvx2Fma();

    check(esimd::runnableKernels<Kernel>().size() == (hasAvx2Kernel ? 2 : 1));
};

auto tKernelExact = test("SincResampler/everyRunnableKernelFiltersExactPhases") = []
{
    struct Step
    {
        int numPhases = 0;
        int phaseStep = 0;
    };

    for (auto [numPhases, phaseStep]:
         {Step {160, 147}, {147, 160}, {1, 1}, {2, 1}, {1, 4}, {3, 7}, {1024, 1023}})
        for (auto numTaps: testedTapCounts)
            checkEveryKernel({.numTaps = numTaps,
                              .numPhases = numPhases,
                              .exactPhases = true,
                              .phaseStep = phaseStep},
                             numPhases);
};

auto tKernelInterpolated =
    test("SincResampler/everyRunnableKernelFiltersInterpolatedPhases") = []
{
    for (auto rates: {Rates {44100, 48001},
                      {48001, 44100},
                      {44100, 62366.8},
                      {44100.5, 11025},
                      {1, 2},
                      {3, 1}})
        for (auto numPhases: {64, 1024})
            for (auto numTaps: testedTapCounts)
                checkEveryKernel({.numTaps = numTaps,
                                  .numPhases = numPhases,
                                  .sourceRate = rates.source,
                                  .targetRate = rates.target},
                                 numPhases + 1);
};
} // namespace
} // namespace SincResamplerTests
