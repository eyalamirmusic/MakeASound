#include "RadialScene.h"

#include "../SceneShaders.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

namespace Visualizer
{
namespace
{
using namespace eacp::GPU;

constexpr auto radialPi = 3.14159265f;

// Lengths are in halves of the window's shorter side.
constexpr auto radialRing = 0.36f;
constexpr auto radialContourRing = 0.265f;
constexpr auto radialContourSwing = 0.085f;
constexpr auto radialCore = 0.125f;
constexpr auto radialTallestBar = 0.34f;
constexpr auto radialFarthestReach = 4.4f;

constexpr auto radialFolds = 6;
constexpr auto radialContourFolds = 3;
constexpr auto radialTurnsPerSecond = 0.011;

constexpr auto radialPointsPerBar = 5.5f;
constexpr auto radialFewestBars = 5;
constexpr auto radialMostBars = 18;

constexpr auto radialKnots = 32;
constexpr auto radialRowsPerRipple = 8;
constexpr auto radialRipplesPerPixel = 3;
constexpr auto radialRippleHeight = 1.7f;
constexpr auto radialTwist = 0.55f;

constexpr auto radialContourPoints = 24;
constexpr auto radialSamplesPerPoint = 64;
constexpr auto radialTriggerSearch = 1536;
constexpr auto radialContourSeconds = 0.045f;

constexpr auto radialStarRows = 1024;
constexpr auto radialStarRowsPerSecond = 1.1;

struct RadialCurvePoint
{
    Float value;
    Float slope;
};

// A cubic B-spline that is even around positions 0 and 1, where the folds meet. The
// slope is per unit of position.
RadialCurvePoint sampleRadialCurve(const InputBuffer& knots,
                                   const Float& position,
                                   int numKnots,
                                   const UInt& firstKnot)
{
    auto count = static_cast<float>(numKnots);
    auto centred = clamp(position, 0.f, 1.f) * count - 0.5f;
    auto below = floor(centred);
    auto t = centred - below;
    auto rest = 1.f - t;

    auto knotAt = [&](float offset)
    {
        auto fromStart = abs(below + offset + 0.5f);
        auto mirrored = count - 0.5f - abs(count - fromStart);
        return knots[firstKnot + toUInt(clamp(mirrored + 0.25f, 0.f, count - 1.f))];
    };

    auto a = knotAt(-1.f);
    auto b = knotAt(0.f);
    auto c = knotAt(1.f);
    auto d = knotAt(2.f);

    auto value = a * rest * rest * rest + b * (t * t * (t * 3.f - 6.f) + 4.f)
                 + c * (rest * rest * (rest * 3.f - 6.f) + 4.f) + d * t * t * t;
    auto slope =
        (b - a) * rest * rest + (c - b) * (1.f + t * rest * 2.f) + (d - c) * t * t;

    return {value * (1.f / 6.f), slope * (0.5f * count)};
}

// Smooths the history's bands into radialKnots per row.
struct RadialKnotsKernel final : ComputeProgram
{
    explicit RadialKnotsKernel(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        auto bandsPerKnot = std::max(numBands / radialKnots, 1);
        auto thread = threadId();
        auto knot = thread % static_cast<unsigned>(radialKnots);
        auto row = thread / static_cast<unsigned>(radialKnots);
        auto firstBand = toFloat(knot) * static_cast<float>(bandsPerKnot);
        auto rowStart = row * static_cast<unsigned>(numBands);

        auto levelAt = [&](int offset)
        {
            auto band = clamp(firstBand + static_cast<float>(offset),
                              0.f,
                              static_cast<float>(numBands - 1));
            return history[rowStart + toUInt(band + 0.25f)];
        };

        auto firstOffset = -(bandsPerKnot / 2);
        auto numOffsets = bandsPerKnot * 2;
        auto sum = levelAt(firstOffset);
        auto highest = sum;

        for (auto index = 1; index < numOffsets; ++index)
        {
            auto level = levelAt(firstOffset + index);
            sum = sum + level;
            highest = max(highest, level);
        }

        auto mean = sum * (1.f / static_cast<float>(numOffsets));
        write(knots, thread, mix(mean, highest, 0.45f));
    }

    int numBands;

    Uniform<InputBuffer> history;
    Uniform<OutputBuffer> knots;

    EACP_SHADER(history, knots)
};

// Finds the steepest rise through zero of the smoothed waveform.
struct RadialTriggerKernel final : ComputeProgram
{
    RadialTriggerKernel() { compile(); }

    void define() override
    {
        auto smoothed = var(0.f);
        auto slower = var(0.f);
        auto steepest = var(0.f);
        auto found = var(0u);
        auto index = var(0u);

        auto visitSample = [&]
        {
            auto before = var(slower.get());
            smoothed = mix(smoothed.get(), waveform[index.get()], 0.02f);
            slower = mix(slower.get(), smoothed.get(), 0.02f);
            auto rise = slower.get() - before.get();
            auto crosses = before.get() <= 0.f && slower.get() > 0.f;

            ifThen(crosses && rise > steepest.get(),
                   [&]
                   {
                       steepest = rise;
                       found = index.get();
                   });

            index += 1u;
        };

        loop(index.get() < static_cast<unsigned>(radialTriggerSearch), visitSample);
        write(trigger, threadId(), toFloat(found.get()));
    }

    Uniform<InputBuffer> waveform;
    Uniform<OutputBuffer> trigger;

    EACP_SHADER(waveform, trigger)
};

struct RadialContourKernel final : ComputeProgram
{
    RadialContourKernel() { compile(); }

    void define() override
    {
        constexpr auto numTaps = 8;
        constexpr auto tapSpacing = radialSamplesPerPoint / numTaps;

        auto point = threadId();
        auto first = toUInt(trigger[point * 0u] + 0.5f)
                     + point * static_cast<unsigned>(radialSamplesPerPoint);
        auto sum = waveform[first];

        for (auto tap = 1; tap < numTaps; ++tap)
            sum = sum + waveform[first + static_cast<unsigned>(tap * tapSpacing)];

        auto driven = sum * (4.5f / static_cast<float>(numTaps));
        auto limited = driven / (1.f + abs(driven));
        write(contour, point, mix(limited, contour[point], kept));
    }

    Uniform<InputBuffer> waveform;
    Uniform<InputBuffer> trigger;
    Uniform<OutputBuffer> contour;
    Uniform<Float> kept;

    EACP_SHADER(waveform, trigger, contour, kept)
};

struct RadialShader final : ShaderProgram
{
    RadialShader(int numBandsToUse, int numRowsToUse)
        : numBands(numBandsToUse)
        , numRows(numRowsToUse)
    {
        compile();
    }

    void define() override
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto position =
            varying(float2(corner.x() * halfWidth, corner.y() * halfHeight));
        setPosition(float4(corner, 0.f, 1.f));

        auto radius = max(length(position), 0.00001f);
        auto offCentre = select(length(position) < 0.00001f, 0.00001f, 0.f);
        auto turns =
            atan2(position.y(), position.x() + offCentre) * (0.5f / radialPi) + turn;

        auto low = energies[Energy::low];
        auto high = energies[Energy::high];

        auto crown = getCrown(turns, radius);
        auto behind = getRipples(turns, radius) + getStars(turns, radius, high);
        auto inside = getCore(turns, radius, low) + getContour(turns, radius);

        setFragment(float4(behind * (1.f - crown.w() * 0.85f) + crown.xyz() + inside
                               + getRing(turns, radius, low),
                           1.f));
    }

    static Float getFold(const Float& turns, int folds)
    {
        return abs(fract(turns * static_cast<float>(folds)) * 2.f - 1.f);
    }

    static Float getFoldsPerLength(const Float& radius, int folds)
    {
        return static_cast<float>(folds) / (radius * radialPi);
    }

    static Float getLine(const Float& pixels, const Float& halfThickness)
    {
        return 1.f - smoothstep(halfThickness - 0.6f, halfThickness + 0.6f, pixels);
    }

    Float getOutwardFade(const Float& travelled)
    {
        return exp(travelled * -2.7f) * (1.f - smoothstep(0.72f, 0.97f, travelled));
    }

    Float3 getRipples(const Float& turns, const Float& radius)
    {
        constexpr auto spacing = static_cast<float>(radialRowsPerRipple);

        auto numRowsAsFloat = static_cast<float>(numRows);
        auto rows = (radius - radialRing) * rowsPerLength;
        auto outside = smoothstep(-1.f, 1.f, rows);
        auto nearest = floor((rows - newestRippleAge) / spacing + 0.25f);
        auto lit = getMist(turns, radius, rows);

        for (auto index = 0; index < radialRipplesPerPixel; ++index)
        {
            auto ripple = nearest - static_cast<float>(index);
            auto age = ripple * spacing + newestRippleAge;
            auto row = toUInt(max(newestRippleRow + numRowsAsFloat * 2.f
                                      - ripple * spacing + 0.5f,
                                  0.f))
                       % static_cast<unsigned>(numRows);

            auto fold = getFold(turns + age * twistPerRow, radialFolds);
            auto curve = sampleRadialCurve(
                knots, fold, radialKnots, row * static_cast<unsigned>(radialKnots));

            auto height = curve.value * curve.value * radialRippleHeight * spacing;
            auto steepness = curve.value * curve.slope * 2.f * radialRippleHeight
                             * spacing / rowsPerLength
                             * getFoldsPerLength(radius, radialFolds);
            auto beneath = age + height - rows;
            auto across =
                abs(beneath) / rowsPerLength / sqrt(1.f + steepness * steepness);

            auto exists =
                select(ripple < 0.f, 0.f, 1.f) * smoothstep(0.f, spacing * 2.f, age);
            auto travelled = age / numRowsAsFloat;
            auto loudness = curve.value * curve.value;
            auto strength = (0.010f + loudness * loudness * 5.f)
                            * getOutwardFade(travelled) * exists;
            auto line =
                getLine(across * pixelsPerLength, pixelScale * 0.65f)
                + exp(across * pixelsPerLength / pixelScale * -0.35f) * 0.12f;

            auto lineSoftness = rowsPerLength / pixelsPerLength;
            auto veil = smoothstep(-lineSoftness, lineSoftness, beneath)
                        * exp(max(beneath, 0.f) * (-3.2f / spacing))
                        * smoothstep(0.f, spacing * 0.6f, rows - age);

            lit = lit
                  + getPaletteColour(fold * 0.98f)
                        * (strength * (line + veil * 0.085f));
        }

        return lit * outside;
    }

    Float3 getMist(const Float& turns, const Float& radius, const Float& rows)
    {
        auto fold = getFold(turns + max(rows, 0.f) * twistPerRow, radialFolds);
        auto level = sampleHistory(
            knots, fold, rows - rowProgress, newestRow, radialKnots, numRows);
        auto travelled = clamp(rows / static_cast<float>(numRows), 0.f, 1.f);
        auto strength = level * level * level * getOutwardFade(travelled) * 0.22f;
        auto halo = exp(radius * radius * -1.6f) * 0.004f;

        return getPaletteColour(fold * 0.98f) * strength
               + getTint(halo, 0.5f, 0.6f, 1.8f);
    }

    Float4 getCrown(const Float& turns, const Float& radius)
    {
        auto fold = getFold(turns, radialFolds);
        auto bar = clamp(floor(fold * numBars), 0.f, numBars - 1.f);
        auto centre = (bar + 0.5f) / numBars;
        auto spread = 0.33f / numBars;

        auto level = max(sampleBands(levels, centre, numBands),
                         max(sampleBands(levels, centre - spread, numBands),
                             sampleBands(levels, centre + spread, numBands)));
        auto height = pow(clamp(level, 0.f, 1.f), 1.8f) * radialTallestBar;

        auto x = abs(fold - centre) / getFoldsPerLength(radius, radialFolds)
                 * pixelsPerLength;
        auto y = (radius - radialRing) * pixelsPerLength - pixelScale * 3.f;
        auto pitch = pixelsPerLength * radialRing * radialPi
                     / (static_cast<float>(radialFolds) * numBars);
        auto barRadius = max(pitch * 0.3f, pixelScale * 0.5f);
        auto top = height * pixelsPerLength;

        auto beyond = max(max(y - top, -y), 0.f);
        auto distance = length(float2(x, beyond)) - barRadius;
        auto body =
            1.f - smoothstep(pixelScale * -0.4f, pixelScale * 0.4f, distance);

        auto along = clamp(y / max(top, 1.f), 0.f, 1.f);
        auto loudness = level * level;
        auto colour = getPaletteColour(centre * 0.98f);
        auto glow = (0.10f + along * along * 1.35f) * (0.12f + loudness * 1.9f);
        auto tip = pow(along + 0.0001f, 8.f) * loudness * 0.8f;
        auto lit = (colour * glow + getTint(tip, 1.f, 1.f, 1.1f)) * body;

        return float4(lit, body);
    }

    Float3 getRing(const Float& turns, const Float& radius, const Float& low)
    {
        auto fold = getFold(turns, radialFolds);
        auto points = abs(radius - radialRing) * pixelsPerLength / pixelScale;
        auto line = 1.f - smoothstep(0.4f, 1.5f, points);
        auto glow = exp(points * -0.16f) * 0.10f;

        return getPaletteColour(fold * 0.98f) * (line + glow) * (0.22f + low * 0.9f);
    }

    Float3 getContour(const Float& turns, const Float& radius)
    {
        auto fold = getFold(turns, radialContourFolds);
        auto curve = sampleRadialCurve(
            contour, fold, radialContourPoints, toUInt(fold * 0.f));

        auto steepness = curve.slope * radialContourSwing
                         * getFoldsPerLength(radius, radialContourFolds);
        auto away =
            abs(radius - radialContourRing - curve.value * radialContourSwing)
            * pixelsPerLength;
        auto line =
            getLine(away / sqrt(1.f + steepness * steepness), pixelScale * 0.7f)
            + exp(away / pixelScale * -0.22f) * 0.10f;
        auto strength = 0.10f + abs(curve.value) * 1.8f;

        return getTint(line * strength, 0.62f, 0.85f, 1.25f);
    }

    Float3 getCore(const Float& turns, const Float& radius, const Float& low)
    {
        auto petals =
            cos(turns * (2.f * radialPi * static_cast<float>(radialFolds)));
        auto size = radialCore * (0.86f + low * 0.32f);
        auto bend = smoothstep(0.f, radialCore, radius) * 0.07f;
        auto scaled = radius / (size * (1.f + petals * bend));

        auto inside = 1.f - smoothstep(0.96f, 1.04f, scaled);
        auto edge = clamp(scaled, 0.f, 1.f);
        auto rim = pow(edge, 7.f) * inside;
        auto outside = exp(max(scaled - 1.f, 0.f) * -3.2f) * (1.f - inside);

        auto centred = smoothstep(0.f, 0.6f, scaled);
        auto swirl = cos(turns * (4.f * radialPi * static_cast<float>(radialFolds))
                         + scaled * 5.f - drifting);
        auto veins = inside * centred * pow(0.5f + swirl * 0.5f, 3.f) * (1.f - edge);
        auto heart = exp(scaled * scaled * -14.f);

        auto power = 0.06f + low * low * 1.1f;
        auto shell = rim * 1.1f + outside * 0.16f + veins * 0.8f;
        return getPaletteColour(0.30f - edge * 0.26f) * (shell * power)
               + getTint(heart * power, 1.5f, 0.75f, 1.3f);
    }

    Float3 getStars(const Float& turns, const Float& radius, const Float& high)
    {
        constexpr auto columns = 6.f;
        constexpr auto rowsPerUnit = 11.f;
        constexpr auto wrap = static_cast<float>(radialStarRows);

        auto across = getFold(turns, radialFolds) * columns;
        auto along = radius * rowsPerUnit - starFlow;
        auto column = min(floor(across), columns - 1.f);
        auto row = floor(along);
        auto wrappedRow = row - floor(row / wrap) * wrap;

        auto seed = float2(column * 7.3f + 1.7f, wrappedRow * 3.1f + 5.1f);
        auto first = getHash(seed);
        auto second = getHash(seed + 41.3f);

        auto x = (across - column - 0.25f - first * 0.5f)
                 / (getFoldsPerLength(radius, radialFolds) * columns);
        auto y = (along - row - 0.25f - second * 0.5f) / rowsPerUnit;
        auto points = length(float2(x, y)) * pixelsPerLength / pixelScale;

        auto chosen = smoothstep(0.45f, 0.75f, getHash(seed + 13.9f));
        auto twinkle =
            0.5f + 0.5f * sin(time * (1.5f + first * 2.5f) + second * 40.f);
        auto field =
            smoothstep(radialRing, radialRing + 0.25f, radius) * exp(radius * -0.7f);
        auto strength = chosen * twinkle * twinkle * field * high * high * 9.f;
        auto dot = exp(points * points * -0.8f) + exp(points * -0.9f) * 0.12f;

        return getTint(strength * dot, 0.75f, 1.f, 1.05f);
    }

    int numBands;
    int numRows;

    Uniform<InputBuffer> levels;
    Uniform<InputBuffer> energies;
    Uniform<InputBuffer> knots;
    Uniform<InputBuffer> contour;
    Uniform<Float> halfWidth;
    Uniform<Float> halfHeight;
    Uniform<Float> pixelsPerLength;
    Uniform<Float> pixelScale;
    Uniform<Float> rowsPerLength;
    Uniform<Float> twistPerRow;
    Uniform<Float> numBars;
    Uniform<Float> newestRow;
    Uniform<Float> rowProgress;
    Uniform<Float> newestRippleRow;
    Uniform<Float> newestRippleAge;
    Uniform<Float> time;
    Uniform<Float> turn;
    Uniform<Float> drifting;
    Uniform<Float> starFlow;

    EACP_SHADER(levels,
                energies,
                knots,
                contour,
                halfWidth,
                halfHeight,
                pixelsPerLength,
                pixelScale,
                rowsPerLength,
                twistPerRow,
                numBars,
                newestRow,
                rowProgress,
                newestRippleRow,
                newestRippleAge,
                time,
                turn,
                drifting,
                starFlow)
};

struct RadialScene final : Scene
{
    void prepare(Device& device,
                 const MakeASound::GPUSpectrumAnalyzer& analyzer,
                 const SceneTarget& target) override
    {
        auto numBands = analyzer.getOptions().numBands;
        numRows = analyzer.getOptions().numHistoryRows;

        knots = makeSilentBuffer(device, numRows * radialKnots);
        trigger = makeSilentBuffer(device, 1);
        contour = makeSilentBuffer(device, radialContourPoints);

        knotsKernel.emplace(numBands);
        knotsKernel->history = analyzer.getHistory();
        knotsKernel->knots = *knots;
        knotsKernel->prepare(device);

        triggerKernel.waveform = analyzer.getWaveform();
        triggerKernel.trigger = *trigger;
        triggerKernel.prepare(device);

        contourKernel.waveform = analyzer.getWaveform();
        contourKernel.trigger = *trigger;
        contourKernel.contour = *contour;
        contourKernel.prepare(device);

        shader.emplace(numBands, numRows);
        shader->setVertices(screenQuad);
        shader->levels = analyzer.getLevels();
        shader->energies = analyzer.getEnergies();
        shader->knots = *knots;
        shader->contour = *contour;
        shader->prepare(target.getPipeline());
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        contourKernel.kept = std::exp(-frame.delta / radialContourSeconds);

        pass.dispatch(*knotsKernel, numRows * radialKnots);
        pass.dispatch(triggerKernel, 1);
        pass.barrier();
        pass.dispatch(contourKernel, radialContourPoints);
        pass.barrier();
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        setGeometry(frame);
        setHistoryPosition(frame.analyzer);

        auto time = static_cast<double>(frame.time);
        auto starRows = static_cast<double>(radialStarRows);
        shader->time = frame.time;
        shader->turn =
            static_cast<float>(std::fmod(time * radialTurnsPerSecond, 1.0));
        shader->drifting = static_cast<float>(std::fmod(time * 0.7, 1000.0));
        shader->starFlow =
            static_cast<float>(std::fmod(time * radialStarRowsPerSecond, starRows));

        pass.draw(*shader);
    }

    void setGeometry(const SceneFrame& frame)
    {
        auto width = static_cast<float>(frame.width);
        auto height = static_cast<float>(frame.height);
        auto pixelsPerLength = std::min(width, height) * 0.5f;
        auto halfWidth = width * 0.5f / pixelsPerLength;
        auto halfHeight = height * 0.5f / pixelsPerLength;
        auto reach =
            std::min(std::hypot(halfWidth, halfHeight), radialFarthestReach);

        auto wedgePoints = pixelsPerLength / frame.pixelScale * radialRing * radialPi
                           / static_cast<float>(radialFolds);
        auto numBars = std::clamp(static_cast<int>(wedgePoints / radialPointsPerBar),
                                  radialFewestBars,
                                  radialMostBars);

        shader->halfWidth = halfWidth;
        shader->halfHeight = halfHeight;
        shader->pixelsPerLength = pixelsPerLength;
        shader->pixelScale = frame.pixelScale;
        shader->rowsPerLength = static_cast<float>(numRows) / (reach - radialRing);
        shader->twistPerRow =
            radialTwist / (static_cast<float>(numRows * radialFolds));
        shader->numBars = static_cast<float>(numBars);
    }

    void setHistoryPosition(const MakeASound::GPUSpectrumAnalyzer& analyzer)
    {
        auto newest = analyzer.getNewestHistoryRow();
        auto progress = static_cast<float>(analyzer.getHistoryRowProgress());
        auto rowsSinceRipple = newest % radialRowsPerRipple;

        shader->newestRow = static_cast<float>(newest);
        shader->rowProgress = progress;
        shader->newestRippleRow = static_cast<float>(newest - rowsSinceRipple);
        shader->newestRippleAge = static_cast<float>(rowsSinceRipple) + progress;
    }

    static Buffer makeSilentBuffer(Device& device, int numFloats)
    {
        auto silence = std::vector<float>(static_cast<std::size_t>(numFloats));
        return device.makeBuffer(std::span<const float> {silence},
                                 BufferUsage::Storage);
    }

    int numRows = 0;

    std::optional<Buffer> knots;
    std::optional<Buffer> trigger;
    std::optional<Buffer> contour;

    std::optional<RadialKnotsKernel> knotsKernel;
    RadialTriggerKernel triggerKernel;
    RadialContourKernel contourKernel;
    std::optional<RadialShader> shader;
};
} // namespace

MakeASound::OwningPointer<Scene> createRadialScene()
{
    return EA::makeOwned<RadialScene>();
}

} // namespace Visualizer
