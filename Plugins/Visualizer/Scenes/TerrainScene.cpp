#include "TerrainScene.h"

#include "../SceneShaders.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace Visualizer
{
namespace
{
using namespace eacp::GPU;
using eacp::Maths::Mat4;
using eacp::Maths::Vec3;
using eacp::Maths::Vec4;

constexpr auto terrainColumns = 416;
constexpr auto terrainMarginColumns = 16;
constexpr auto terrainSideMargin = 0.16f;

// Must divide the number of history rows, for the ridges to stay on their rows.
constexpr auto terrainRowsPerRidge = 4;
constexpr auto terrainNumLanes = 32.f;

constexpr auto terrainPeakHeight = 1.4f;
constexpr auto terrainHalfWidth = 1.5f;
constexpr auto terrainFrontDepth = 1.3f;
constexpr auto terrainFieldOfView = 0.733f;

struct TerrainVertex
{
    // Across the frequency range, 0 to 1 plus the margins.
    float across;

    // -1 is the foot of the front face, 0 its edge, and 1 the newest history row.
    float row;
};

struct TerrainMoodKernel final : ComputeProgram
{
    TerrainMoodKernel() { compile(); }

    void define() override
    {
        auto thread = threadId();
        auto previous = mood[thread];
        write(mood, thread, mix(previous, energies[Energy::low], follow));
    }

    Uniform<InputBuffer> energies;
    Uniform<OutputBuffer> mood;
    Uniform<Float> follow;

    EACP_SHADER(energies, mood, follow)
};

Float3 getTerrainHaze(const Float2& screen, const Float& horizon, const Float& mood)
{
    auto fromHorizon = abs(screen.y() - horizon);
    auto x = screen.x() - 0.5f;
    auto reach = exp(x * x * -5.f);
    auto band = exp(fromHorizon * -26.f) * 0.10f + exp(fromHorizon * -7.f) * 0.035f;
    auto colour = getPaletteColour(screen.x() * 0.72f + 0.14f);

    return colour * band * reach * (0.35f + mood * 1.5f)
           + getTint(exp(fromHorizon * -4.f), 0.0010f, 0.0014f, 0.0050f);
}

struct TerrainSkyShader final : ShaderProgram
{
    TerrainSkyShader() { compile(); }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto screen = varying(getScreenPosition(position));
        setPosition(float4(position, 1.f, 1.f));

        auto slowBass = mood[0u];
        auto above = clamp((screen.y() - horizon) / (1.f - horizon), 0.f, 1.f);

        auto haze = getTerrainHaze(screen, horizon, slowBass);
        auto lit = haze + getAurora(screen, above, slowBass) + getStars(above);
        setFragment(float4(lit, 1.f));
    }

    Float3 getAurora(const Float2& screen, const Float& above, const Float& slowBass)
    {
        auto x = screen.x() * aspect;
        auto bend = getNoise(float2(x * 1.3f + time * 0.03f, above * 1.2f));
        auto folds = getNoise(float2(x * 3.1f + bend * 2.2f - time * 0.05f,
                                     above * 0.7f + time * 0.04f));
        auto curtain = smoothstep(0.35f, 0.95f, folds);
        auto rise = smoothstep(0.f, 0.18f, above) * exp(above * -2.6f);
        auto colour = getPaletteColour(screen.x() * 0.8f + bend * 0.25f);

        return colour * curtain * rise * (0.04f + slowBass * 0.13f);
    }

    Float3 getStars(const Float& above)
    {
        auto pixel = fragmentCoordinate();
        auto cells = float2(pixel.x() + starDrift, pixel.y()) / (pixelScale * 17.f);
        auto cell = floor(cells);
        auto chance = getHash(cell + 3.f);
        auto centre =
            float2(getHash(cell + 41.f), getHash(cell + 97.f)) * 0.6f + 0.2f;

        auto fromStar = length(cells - cell - centre) * 17.f;
        auto dot = 1.f - smoothstep(0.35f, 1.15f, fromStar);
        auto twinkle = 0.75f + sin(time * 0.7f + chance * 400.f) * 0.25f;
        auto isStar = smoothstep(0.80f, 1.f, chance);
        auto brightness = dot * isStar * twinkle * smoothstep(0.05f, 0.6f, above);

        return getTint(brightness, 0.20f, 0.24f, 0.34f);
    }

    Uniform<InputBuffer> mood;
    Uniform<Float> horizon;
    Uniform<Float> aspect;
    Uniform<Float> pixelScale;
    Uniform<Float> starDrift;
    Uniform<Float> time;

    EACP_SHADER(mood, horizon, aspect, pixelScale, starDrift, time)
};

struct TerrainSurface : ShaderProgram
{
    TerrainSurface(int numBandsToUse, int numRowsToUse)
        : numBands(numBandsToUse)
        , numRows(numRowsToUse)
    {
    }

    // Causal, so that a row keeps its shape once it is no longer the newest.
    Float getLevel(const Float& across, const Float& age)
    {
        auto inside = smoothstep(-0.035f, 0.02f, across)
                      * (1.f - smoothstep(0.98f, 1.035f, across));

        return (getRowLevel(across, age) * 0.4f
                + getRowLevel(across, age + 1.f) * 0.4f
                + getRowLevel(across, age + 2.f) * 0.2f)
               * inside;
    }

    Float getRowLevel(const Float& across, const Float& age)
    {
        auto oldest = static_cast<float>(numRows - 1);
        auto row =
            toUInt(newestRow + static_cast<float>(numRows) - min(age, oldest) + 0.5f)
            % static_cast<unsigned>(numRows);
        auto firstBand = row * static_cast<unsigned>(numBands);

        auto lastBand = static_cast<float>(numBands - 1);
        auto centred =
            clamp(across * static_cast<float>(numBands) - 0.5f, 0.f, lastBand);
        auto below = floor(centred);
        auto t = centred - below;
        auto rest = 1.f - t;

        auto bandAt = [&](float offset)
        {
            return history[firstBand + toUInt(clamp(below + offset, 0.f, lastBand))];
        };

        return (bandAt(-1.f) * rest * rest * rest
                + bandAt(0.f) * (t * t * (t * 3.f - 6.f) + 4.f)
                + bandAt(1.f) * (rest * rest * (rest * 3.f - 6.f) + 4.f)
                + bandAt(2.f) * t * t * t)
               * (1.f / 6.f);
    }

    Float3 getPoint(const Float& across, const Float& distance, const Float& level)
    {
        auto depth = distance * (0.075f + distance * 0.0021f);
        auto spread = terrainHalfWidth * 2.f * (1.f + depth * 0.21f);
        auto x = (across - 0.5f) * aspect * spread;

        auto tilted = clamp(level * (0.88f + across * 0.24f), 0.f, 1.f);
        auto sinking = 1.f - smoothstep(0.7f, 0.96f, getProgressAway(distance));
        auto elevation = pow(tilted + 0.0001f, 1.9f) * terrainPeakHeight
                         * (1.f + depth * 0.055f) * sinking;

        return float3(x, elevation, -depth);
    }

    Float getProgressAway(const Float& distance) const
    {
        return distance / static_cast<float>(numRows - 1);
    }

    // The treble is quieter in most music.
    static Float getLoudness(const Float& across, const Float& level)
    {
        return clamp(level * (0.92f + across * 0.38f), 0.f, 1.f);
    }

    static Float3 getColour(const Float& across, const Float& loudness)
    {
        return getPaletteColour(across * 0.96f - loudness * 0.04f);
    }

    static Float getSides(const Float& across)
    {
        return smoothstep(-terrainSideMargin, -0.02f, across)
               * (1.f - smoothstep(1.02f, 1.f + terrainSideMargin, across));
    }

    int numBands;
    int numRows;

    Uniform<InputBuffer> history;
    Uniform<Float4x4> viewProjection;
    Uniform<Float> newestRow;
    Uniform<Float> aspect;
    Uniform<Float> width;
    Uniform<Float> height;
    Uniform<Float> pixelScale;
};

struct TerrainShader final : TerrainSurface
{
    TerrainShader(int numBandsToUse, int numRowsToUse)
        : TerrainSurface(numBandsToUse, numRowsToUse)
    {
        compile();
    }

    void define() override
    {
        auto across = vertexInput(&TerrainVertex::across);
        auto row = vertexInput(&TerrainVertex::row);

        auto isFoot = row < -0.5f;
        auto age = max(row - 1.f, 0.f);
        auto distance = select(row < 0.5f, 0.f, age + progress);

        auto level = getLevel(across, age);
        auto surface = getPoint(across, distance, level);
        auto drop = select(isFoot, terrainFrontDepth, 0.f);
        auto point = float3(surface.x(), surface.y() - drop, surface.z());

        auto step = 1.f / static_cast<float>(numBands);
        auto right = getPoint(across + step, distance, getLevel(across + step, age));
        auto left = getPoint(across - step, distance, getLevel(across - step, age));
        auto behind = getPoint(across, distance + 1.f, getLevel(across, age + 1.f));
        auto normal = normalize(cross(right - left, behind - surface));

        auto withinTriangle =
            Interpolation::perspective(InterpolationSampling::Centroid);
        auto grid = float2(across * terrainNumLanes,
                           (newestRow + progress - distance)
                               / static_cast<float>(terrainRowsPerRidge));

        setPosition(viewProjection * float4(point, 1.f));
        shade(varying(across, withinTriangle),
              varying(distance, withinTriangle),
              varying(level, withinTriangle),
              varying(drop, withinTriangle),
              varying(normal, withinTriangle),
              varying(point, withinTriangle),
              varying(grid));
    }

    static Float getLane(const Float& position, const Float& halfWidth)
    {
        return getLine(position, fwidth(position), halfWidth);
    }

    // Limits a line's height on screen, and so its spikes on narrow crests.
    static Float getRidge(const Float& position, const Float& halfWidth)
    {
        constexpr auto longestMitre = 4.f;
        auto perPixel = min(fwidth(position), abs(dfdy(position)) * longestMitre);
        return getLine(position, perPixel, halfWidth);
    }

    static Float getLine(const Float& position,
                         const Float& positionPerPixel,
                         const Float& halfWidth)
    {
        auto perPixel = max(positionPerPixel, 0.00001f);
        auto pixels = abs(fract(position + 0.5f) - 0.5f) / perPixel;
        auto line = 1.f - smoothstep(halfWidth * 0.3f, halfWidth + 1.2f, pixels);
        auto average = min(perPixel * halfWidth * 2.f, 0.3f);

        return mix(line, average, smoothstep(0.08f, 0.3f, perPixel));
    }

    void shade(const Float& across,
               const Float& distance,
               const Float& level,
               const Float& drop,
               const Float3& normal,
               const Float3& point,
               const Float2& grid)
    {
        auto pixel = fragmentCoordinate();
        auto screen = float2(pixel.x() / width, 1.f - pixel.y() / height);

        auto loudness = getLoudness(across, level);
        auto power = loudness * loudness * loudness;
        auto colour = getColour(across, loudness);
        auto onFace = smoothstep(0.f, 0.002f, drop);

        auto lane = getLane(grid.x(), pixelScale * 0.45f);
        auto ridge = getRidge(grid.y(), pixelScale * 0.65f);

        auto toEye = normalize(eye - point);
        auto facing = abs(dot(normalize(normal), toEye));
        auto rim = pow(1.f - min(facing, 0.999f), 3.f);

        auto fill = 0.004f + power * 0.09f + rim * (0.008f + loudness * 0.09f);
        auto lines =
            ridge * (0.035f + power * 2.0f) + lane * (0.018f + power * 0.35f);
        auto hot = getTint(ridge * power * power, 0.7f, 0.7f, 0.8f);
        auto ground = (colour * (fill + lines) + hot) * (1.f - onFace);

        auto face = colour * exp(drop * -4.5f) * (0.01f + power * 0.30f) * onFace;

        auto away = getProgressAway(distance);
        auto clear = exp(away * -1.7f) * (1.f - smoothstep(0.62f, 0.95f, away));
        auto slowBass = mood[0u];
        auto haze = getTerrainHaze(screen, horizon, slowBass);

        auto lit = mix(haze, ground + face, clear * getSides(across));
        setFragment(float4(lit, 1.f));
    }

    Uniform<InputBuffer> mood;
    Uniform<Float3> eye;
    Uniform<Float> progress;
    Uniform<Float> horizon;

    EACP_SHADER(history,
                mood,
                viewProjection,
                eye,
                newestRow,
                progress,
                aspect,
                horizon,
                width,
                height,
                pixelScale)
};

struct TerrainEdgeVertex
{
    float from;
    float to;

    // 0 at from, 1 at to.
    float end;

    // -1 or 1.
    float side;
};

// The live spectrum along the front edge, as segments with round ends.
struct TerrainEdgeShader final : TerrainSurface
{
    static constexpr auto halfWidth = 3.f;

    TerrainEdgeShader(int numBandsToUse, int numRowsToUse)
        : TerrainSurface(numBandsToUse, numRowsToUse)
    {
        compile();
    }

    void define() override
    {
        auto from = vertexInput(&TerrainEdgeVertex::from);
        auto to = vertexInput(&TerrainEdgeVertex::to);
        auto end = vertexInput(&TerrainEdgeVertex::end);
        auto side = vertexInput(&TerrainEdgeVertex::side);

        auto start = getScreenPoint(from);
        auto along = getScreenPoint(to) - start;
        auto length = max(eacp::GPU::length(along), 0.0001f);
        auto direction = along / length;
        auto normal = float2(-direction.y(), direction.x());

        auto beside = side * halfWidth;
        auto ahead = end * length + (end * 2.f - 1.f) * halfWidth;
        auto position = start + direction * ahead + normal * beside;
        auto toClip = 2.f * pixelScale;

        setPosition(float4(position.x() * toClip / width,
                           position.y() * toClip / height,
                           0.f,
                           1.f));

        auto across = mix(from, to, end);
        shade(varying(across),
              varying(getLevel(across, across * 0.f)),
              varying(float3(ahead, beside, length)));
    }

    // In points from the centre.
    Float2 getScreenPoint(const Float& across)
    {
        auto now = across * 0.f;
        auto clip = viewProjection
                    * float4(getPoint(across, now, getLevel(across, now)), 1.f);
        return float2(clip.x() * width, clip.y() * height)
               / (clip.w() * pixelScale * 2.f);
    }

    void shade(const Float& across, const Float& level, const Float3& within)
    {
        auto loudness = getLoudness(across, level);
        auto beyond = max(max(-within.x(), within.x() - within.z()), 0.f);
        auto squared = beyond * beyond + within.y() * within.y();
        auto line = exp(squared * -0.9f);
        auto white = loudness * loudness * loudness * 0.6f;
        auto lit = getColour(across, loudness) * (0.08f + loudness * 2.0f) + white;

        setFragment(float4(lit * line * getSides(across), 1.f));
    }

    EACP_SHADER(
        history, viewProjection, newestRow, aspect, width, height, pixelScale)
};

struct TerrainCamera
{
    TerrainCamera(float time, float aspect)
    {
        auto sway = std::sin(time * 0.11f);
        auto lift = std::sin(time * 0.083f + 1.f);

        eye = {sway * 0.34f, 2.3f + lift * 0.12f, 3.85f};
        auto target = Vec3 {sway * -0.25f, 0.62f, -4.f};

        viewProjection = Mat4::perspective(aspect, terrainFieldOfView, 0.1f, 120.f)
                         * Mat4::lookAt(eye, target, {0.f, 1.f, 0.f});

        auto ahead =
            viewProjection * Vec4 {target.x - eye.x, 0.f, target.z - eye.z, 0.f};
        horizon = ahead.y / ahead.w * 0.5f + 0.5f;
        heading = (target.x - eye.x) / (eye.z - target.z);
    }

    Vec3 eye;
    Mat4 viewProjection;
    float horizon = 0.f;
    float heading = 0.f;
};

struct TerrainScene final : Scene
{
    void prepare(Device& device,
                 const MakeASound::GPUSpectrumAnalyzer& analyzer,
                 const SceneTarget& target) override
    {
        auto& options = analyzer.getOptions();
        auto silence = std::array {0.f};
        mood.emplace(device.makeBuffer(std::span<const float> {silence},
                                       BufferUsage::Storage));

        moodKernel.energies = analyzer.getEnergies();
        moodKernel.mood = *mood;
        moodKernel.prepare(device);

        sky.setVertices(screenQuad);
        sky.mood = *mood;
        sky.prepare(target.getPipeline());

        terrain.emplace(options.numBands, options.numHistoryRows);
        makeMesh(options.numHistoryRows);
        terrain->history = analyzer.getHistory();
        terrain->mood = *mood;
        terrain->prepare(target.getPipeline(BlendMode::None, true));

        edge.emplace(options.numBands, options.numHistoryRows);
        makeEdge();
        edge->history = analyzer.getHistory();
        edge->prepare(getEdgePipeline(target));
    }

    static RenderPipelineDescriptor getEdgePipeline(const SceneTarget& target)
    {
        auto brightest = BlendState {};
        brightest.enabled = true;
        brightest.destinationColor = BlendFactor::One;
        brightest.colorOperation = BlendOperation::Max;
        brightest.destinationAlpha = BlendFactor::One;
        brightest.alphaOperation = BlendOperation::Max;

        auto pipeline = target.getPipeline();
        pipeline.blend = brightest;
        return pipeline;
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        moodKernel.follow = 1.f - std::exp(frame.delta * -1.8f);
        pass.dispatch(moodKernel, 1);
        pass.barrier();
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto aspect = frame.getAspect();
        auto camera = TerrainCamera {frame.time, aspect};
        auto height = static_cast<float>(frame.height);

        sky.horizon = camera.horizon;
        sky.aspect = aspect;
        sky.pixelScale = frame.pixelScale;
        sky.starDrift = camera.heading * height * 1.3f;
        sky.time = frame.time;
        pass.draw(sky);

        place(*terrain, camera, frame);
        terrain->eye = camera.eye;
        terrain->progress =
            static_cast<float>(frame.analyzer.getHistoryRowProgress());
        terrain->horizon = camera.horizon;
        pass.draw(*terrain);

        place(*edge, camera, frame);
        pass.draw(*edge);
    }

    static void place(TerrainSurface& surface,
                      const TerrainCamera& camera,
                      const SceneFrame& frame)
    {
        auto height = static_cast<float>(frame.height);

        surface.viewProjection = camera.viewProjection;
        surface.newestRow = static_cast<float>(frame.analyzer.getNewestHistoryRow());
        surface.aspect = frame.getAspect();
        surface.width = static_cast<float>(frame.width);
        surface.height = height;
        surface.pixelScale =
            std::clamp(height / 480.f, frame.pixelScale * 0.6f, frame.pixelScale);
    }

    // Close together within the frequency range, further apart in the flat margins.
    static float getAcross(int column)
    {
        constexpr auto numInner = terrainColumns - 2 * terrainMarginColumns;
        auto inner = column - terrainMarginColumns;
        auto beyond = std::max(-inner, inner - numInner);

        if (beyond <= 0)
            return static_cast<float>(inner) / static_cast<float>(numInner);

        auto outside = terrainSideMargin * static_cast<float>(beyond)
                       / static_cast<float>(terrainMarginColumns);
        return inner < 0 ? -outside : 1.f + outside;
    }

    void makeMesh(int numHistoryRows)
    {
        auto numRows = numHistoryRows + 1;
        auto vertices = std::vector<TerrainVertex> {};
        auto indices = std::vector<std::uint32_t> {};

        for (auto row = 0; row < numRows; ++row)
            for (auto column = 0; column <= terrainColumns; ++column)
                vertices.push_back({getAcross(column), static_cast<float>(row - 1)});

        for (auto row = 0; row < numRows - 1; ++row)
        {
            for (auto column = 0; column < terrainColumns; ++column)
            {
                auto front =
                    static_cast<std::uint32_t>(row * (terrainColumns + 1) + column);
                auto back = front + static_cast<std::uint32_t>(terrainColumns + 1);

                for (auto index: {front, front + 1, back, back, front + 1, back + 1})
                    indices.push_back(index);
            }
        }

        terrain->setVertices(vertices);
        terrain->setIndices(indices.data(), static_cast<int>(indices.size()));
    }

    void makeEdge()
    {
        auto vertices = std::vector<TerrainEdgeVertex> {};

        for (auto column = 0; column < terrainColumns; ++column)
        {
            auto from = getAcross(column);
            auto to = getAcross(column + 1);

            for (auto& corner: screenQuad)
                vertices.push_back({from,
                                    to,
                                    corner.position[0] * 0.5f + 0.5f,
                                    corner.position[1]});
        }

        edge->setVertices(vertices);
    }

    std::optional<Buffer> mood;
    TerrainMoodKernel moodKernel;
    TerrainSkyShader sky;
    std::optional<TerrainShader> terrain;
    std::optional<TerrainEdgeShader> edge;
};
} // namespace

MakeASound::OwningPointer<Scene> createTerrainScene()
{
    return EA::makeOwned<TerrainScene>();
}

} // namespace Visualizer
