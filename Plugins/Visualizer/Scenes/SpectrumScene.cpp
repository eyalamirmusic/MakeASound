#include "SpectrumScene.h"

#include "../SceneShaders.h"

#include <algorithm>

namespace Visualizer
{
namespace
{
using namespace eacp::GPU;

constexpr auto horizonHeight = 0.30f;
constexpr auto tallestBar = 0.60f;
constexpr auto sideMargin = 0.055f;
constexpr auto reflectionStretch = 1.35f;

constexpr auto pointsPerBar = 11.f;
constexpr auto fewestBars = 40;
constexpr auto mostBars = 112;

struct SpectrumShader final : ShaderProgram
{
    explicit SpectrumShader(int numBandsToUse)
        : numBands(numBandsToUse)
    {
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto screen = varying(getScreenPosition(position));
        setPosition(float4(position, 0.f, 1.f));

        auto fromHorizon = screen.y() - horizonHeight;
        auto isReflected = fromHorizon < 0.f;
        auto depth = clamp(fromHorizon * (-1.f / horizonHeight), 0.f, 1.f);
        auto above = abs(fromHorizon) * select(isReflected, reflectionStretch, 1.f);

        auto swell = sin(depth * 13.f - time * 1.3f + screen.x() * 9.f);
        auto ripple = swell * depth * 0.0028f;
        auto across = (screen.x() + ripple - sideMargin) / (1.f - 2.f * sideMargin);

        auto visible = select(isReflected, exp(depth * -3.4f) * 0.38f, 1.f);
        auto softness = pixelScale * (0.7f + depth * 7.f);

        auto picture = getBars(across, above, softness) + getAura(across, above);
        auto backdrop = getBackdrop(screen, fromHorizon);
        auto lit = picture * visible + backdrop + getHorizon(screen, fromHorizon);

        setFragment(float4(lit, 1.f));
    }

    static Float getHeight(const Float& level, const Float& across)
    {
        auto tilted = clamp(level * (0.88f + across * 0.24f), 0.f, 1.f);
        return pow(tilted, 1.7f) * tallestBar;
    }

    static Float getBoxDistance(const Float& x,
                                const Float& y,
                                const Float& halfWidth,
                                const Float& halfHeight,
                                const Float& radius)
    {
        auto outsideX = abs(x) - halfWidth + radius;
        auto outsideY = abs(y) - halfHeight + radius;
        auto outside = length(float2(max(outsideX, 0.f), max(outsideY, 0.f)));
        return outside + min(max(outsideX, outsideY), 0.f) - radius;
    }

    static Float getCoverage(const Float& distance, const Float& softness)
    {
        return 1.f - smoothstep(-softness, softness, distance);
    }

    Float3 getBars(const Float& across, const Float& above, const Float& softness)
    {
        auto bar = clamp(floor(across * numBars), 0.f, numBars - 1.f);
        auto centre = (bar + 0.5f) / numBars;

        auto pitch = width * (1.f - 2.f * sideMargin) / numBars;
        auto halfWidth = pitch * 0.33f;
        auto x = (across - centre) * numBars * pitch;
        auto y = above * height - pixelScale * 2.f;

        auto level = sampleBands(levels, centre, numBands);
        auto top = getHeight(level, centre) * height + halfWidth * 2.f;
        auto body = getCoverage(
            getBoxDistance(x, y - top * 0.5f, halfWidth, top * 0.5f, halfWidth),
            softness);

        auto along = clamp(y / top, 0.f, 1.f);
        auto loudness = level * level;
        auto colour = getPaletteColour(centre * 0.96f - loudness * 0.05f);
        auto glow = (0.10f + along * along * 1.35f) * (0.25f + loudness * 2.2f);
        auto tip = pow(along, 10.f) * loudness;
        auto bars = colour * glow + getTint(tip, 1.1f, 1.1f, 1.2f);

        auto peak = sampleBands(peaks, centre, numBands);
        auto peakY =
            getHeight(peak, centre) * height + halfWidth * 2.f + pixelScale * 4.f;
        auto capHeight = max(halfWidth * 0.28f, pixelScale * 0.8f);
        auto cap = getCoverage(
            getBoxDistance(x, y - peakY, halfWidth, capHeight, capHeight), softness);
        auto held = cap * smoothstep(0.08f, 0.25f, peak);

        return bars * body + (colour * 0.9f + 0.45f) * held;
    }

    Float3 getAura(const Float& across, const Float& above)
    {
        auto level = sampleBandsSmoothly(levels, across, numBands);
        auto curve = getHeight(level, across);
        auto outside = exp(max(above - curve, 0.f) * -11.f);
        auto inside = clamp(above / (curve + 0.02f), 0.f, 1.f);
        auto sides = smoothstep(-0.06f, 0.06f, across)
                     * (1.f - smoothstep(0.94f, 1.06f, across));
        auto strength = outside * inside * inside * curve * sides * 0.55f;

        return getPaletteColour(across) * strength;
    }

    Float3 getBackdrop(const Float2& screen, const Float& fromHorizon)
    {
        auto low = energies[Energy::low];
        auto pulse = low * low;

        auto x = (screen.x() - 0.5f) * 1.5f;
        auto y = fromHorizon * 1.9f;
        auto halo = exp((x * x + y * y) * -2.6f);

        auto drift = float2(screen.x() * 3.2f + time * 0.035f,
                            screen.y() * 2.4f - time * 0.05f);
        auto fog = getNoise(drift) * 0.65f + getNoise(drift * 2.3f + 7.f) * 0.35f;
        auto haze = halo * (0.35f + fog * 0.9f);

        auto wash = getPaletteColour(screen.x() * 0.75f + 0.14f);
        return wash * haze * (0.012f + pulse * 0.10f)
               + getTint(haze, 0.004f, 0.006f, 0.020f);
    }

    Float3 getHorizon(const Float2& screen, const Float& fromHorizon)
    {
        auto pixels = abs(fromHorizon) * height / pixelScale;
        auto line = exp(pixels * -0.9f) * 0.35f + exp(pixels * -0.09f) * 0.05f;
        auto reach = 1.f - smoothstep(0.25f, 0.5f, abs(screen.x() - 0.5f));
        auto level = sampleBandsSmoothly(levels, screen.x(), numBands);

        return getPaletteColour(screen.x()) * line * reach * (0.25f + level * 1.6f);
    }

    int numBands;

    Uniform<InputBuffer> levels;
    Uniform<InputBuffer> peaks;
    Uniform<InputBuffer> energies;
    Uniform<Float> numBars;
    Uniform<Float> width;
    Uniform<Float> height;
    Uniform<Float> pixelScale;
    Uniform<Float> time;

    EACP_SHADER(levels, peaks, energies, numBars, width, height, pixelScale, time)
};

struct SpectrumScene final : Scene
{
    void prepare(Device&,
                 const MakeASound::GPUSpectrumAnalyzer& analyzer,
                 const SceneTarget& target) override
    {
        shader.emplace(analyzer.getOptions().numBands);
        shader->setVertices(screenQuad);
        shader->levels = analyzer.getLevels();
        shader->peaks = analyzer.getPeaks();
        shader->energies = analyzer.getEnergies();
        shader->prepare(target.getPipeline());
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        auto points = static_cast<float>(frame.width) / frame.pixelScale;
        auto numBars = std::clamp(
            static_cast<int>(points / pointsPerBar), fewestBars, mostBars);

        shader->numBars = static_cast<float>(numBars);
        shader->width = static_cast<float>(frame.width);
        shader->height = static_cast<float>(frame.height);
        shader->pixelScale = frame.pixelScale;
        shader->time = frame.time;
        pass.draw(*shader);
    }

    std::optional<SpectrumShader> shader;
};
} // namespace

MakeASound::OwningPointer<Scene> createSpectrumScene()
{
    return EA::makeOwned<SpectrumScene>();
}

} // namespace Visualizer
