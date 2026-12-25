#include "LiquidScene.h"

#include "LiquidRaymarcher.h"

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

constexpr auto liquidMostPixels = 1.7e6f;
constexpr auto liquidSettlingSteps = 60;
constexpr auto liquidSettlingDelta = 1.f / 30.f;

struct LiquidUpscaler final : ShaderProgram
{
    LiquidUpscaler()
    {
        source.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
        compile();
    }

    void define() override
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(corner));
        setPosition(float4(corner, 0.f, 1.f));

        auto texel = float2(texelWidth, texelHeight);
        auto colourAt = [&](const Float2& texels)
        { return sample(source, uv + texels * texel).xyz(); };
        auto cornerAt = [&](float x, float y)
        { return getPerceived(colourAt(float2(constant(x), y))); };

        auto centre = colourAt(float2(constant(0.f), 0.f));
        auto middle = getPerceived(centre);
        auto topLeft = cornerAt(-0.5f, -0.5f);
        auto topRight = cornerAt(0.5f, -0.5f);
        auto bottomLeft = cornerAt(-0.5f, 0.5f);
        auto bottomRight = cornerAt(0.5f, 0.5f);

        auto darkest =
            min(middle, min(min(topLeft, topRight), min(bottomLeft, bottomRight)));
        auto brightest =
            max(middle, max(max(topLeft, topRight), max(bottomLeft, bottomRight)));
        auto contrast = brightest - darkest;

        auto along = float2(bottomLeft + bottomRight - topLeft - topRight,
                            topLeft + bottomLeft - topRight - bottomRight);
        auto smallest = min(abs(along.x()), abs(along.y())) + 0.008f;
        auto edge = clamp(along / smallest, -3.f, 3.f);

        auto narrow = (colourAt(edge * -0.167f) + colourAt(edge * 0.167f)) * 0.5f;
        auto wide =
            narrow * 0.5f + (colourAt(edge * -0.5f) + colourAt(edge * 0.5f)) * 0.25f;
        auto wideLight = getPerceived(wide);
        auto smoothed =
            select(wideLight < darkest || wideLight > brightest, narrow, wide);
        auto amount = smoothstep(0.02f, 0.07f, contrast);

        setFragment(float4(mix(centre, smoothed, amount), 1.f));
    }

    static Float getPerceived(const Float3& light)
    {
        auto luminance = max(getLuminance(light), 0.f);
        return sqrt(luminance / (luminance + 0.6f));
    }

    Uniform<Texture2D> source;
    Uniform<Float> texelWidth;
    Uniform<Float> texelHeight;

    EACP_SHADER(source, texelWidth, texelHeight)
};

std::vector<float> getInitialMotion()
{
    constexpr auto goldenRatio = 0.6180339887;
    auto motion = std::vector<float>(Liquid::Motion::count);

    for (auto slot = Liquid::Motion::waves; slot < Liquid::Motion::count; ++slot)
    {
        auto turns = slot * goldenRatio;
        motion[static_cast<std::size_t>(slot)] =
            static_cast<float>(turns - std::floor(turns));
    }

    return motion;
}

struct LiquidScene final : Scene
{
    void prepare(Device& deviceToUse,
                 const MakeASound::GPUSpectrumAnalyzer& analyzer,
                 const SceneTarget& target) override
    {
        device = &deviceToUse;

        motion = makeBuffer(getInitialMotion());
        balls = makeBuffer(std::vector<float>(Liquid::numBalls * 4));

        for (auto& pool: pools)
            pool = makeBuffer(
                std::vector<float>(Liquid::poolCells * Liquid::poolCells * 2));

        motionKernel.energies = analyzer.getEnergies();
        motionKernel.motion = *motion;
        motionKernel.balls = *balls;
        motionKernel.prepare(deviceToUse);

        poolKernel.motion = *motion;
        poolKernel.balls = *balls;
        poolKernel.prepare(deviceToUse);

        auto prepareRaymarcher = [&](auto& kernel)
        {
            kernel.motion = *motion;
            kernel.balls = *balls;
            kernel.prepare(deviceToUse);
        };

        prepareRaymarcher(marchKernel);
        prepareRaymarcher(bodyKernel);
        prepareRaymarcher(pictureKernel);

        upscaler.setVertices(screenQuad);
        upscaler.prepare(target.getPipeline());
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        if (!isSettled)
        {
            for (auto step = 0; step < liquidSettlingSteps; ++step)
                advance(pass, liquidSettlingDelta);

            isSettled = true;
        }

        if (frame.delta > 0.f)
            advance(pass, frame.delta);

        resize(frame);
        pictureKernel.pool = *pools[currentPool];

        auto raymarch = [&](auto& kernel)
        {
            setCamera(kernel, frame);
            pass.dispatch(kernel, image->width(), image->height());
            pass.barrier();
        };

        raymarch(marchKernel);
        raymarch(bodyKernel);
        raymarch(pictureKernel);
    }

    void draw(RenderPass& pass, const SceneFrame&) override
    {
        upscaler.source = *image;
        upscaler.texelWidth = 1.f / static_cast<float>(image->width());
        upscaler.texelHeight = 1.f / static_cast<float>(image->height());
        pass.draw(upscaler);
    }

    void advance(ComputePass& pass, float delta)
    {
        motionKernel.delta = delta;
        pass.dispatch(motionKernel, 1);
        pass.barrier();

        auto numSteps = std::max(
            static_cast<int>(std::ceil(delta / LiquidPoolKernel::longestStep)), 1);
        poolKernel.delta = delta / static_cast<float>(numSteps);

        for (auto step = 0; step < numSteps; ++step)
        {
            poolKernel.before = *pools[currentPool];
            currentPool = 1 - currentPool;
            poolKernel.after = *pools[currentPool];
            pass.dispatch(poolKernel, Liquid::poolCells, Liquid::poolCells);
            pass.barrier();
        }
    }

    void resize(const SceneFrame& frame)
    {
        auto pixels =
            static_cast<float>(frame.width) * static_cast<float>(frame.height);
        auto scale = std::min(1.f, std::sqrt(liquidMostPixels / pixels));
        auto scaled = [&](int side)
        {
            return std::max(
                static_cast<int>(std::lround(static_cast<float>(side) * scale)), 1);
        };

        auto width = scaled(frame.width);
        auto height = scaled(frame.height);

        if (image && image->width() == width && image->height() == height)
            return;

        auto descriptor = TextureDescriptor {};
        descriptor.width = width;
        descriptor.height = height;
        descriptor.format = TextureFormat::RGBA16Float;
        descriptor.computeWrite = true;
        body.emplace(device->makeTexture(descriptor));
        image.emplace(device->makeTexture(descriptor));
        descriptor.format = TextureFormat::RG32Float;
        hits.emplace(device->makeTexture(descriptor));

        marchKernel.target = *hits;
        bodyKernel.hits = *hits;
        bodyKernel.target = *body;
        pictureKernel.body = *body;
        pictureKernel.target = *image;
    }

    void setCamera(LiquidRaymarcher& raymarcher, const SceneFrame& frame) const
    {
        constexpr auto halfViewHeight = 0.335f;
        constexpr auto narrowestHalfView = 0.40f;

        auto width = static_cast<float>(image->width());
        auto height = static_cast<float>(image->height());
        auto halfView =
            std::max(halfViewHeight, narrowestHalfView / frame.getAspect());

        auto yaw = 0.42f * std::sin(frame.time * 0.061f);
        auto pitch = 0.17f + 0.045f * std::sin(frame.time * 0.083f + 1.f);

        raymarcher.width = width;
        raymarcher.height = height;
        raymarcher.pixelSize = halfView / height;
        raymarcher.cameraDistance = 4.4f + 0.16f * std::sin(frame.time * 0.047f);
        raymarcher.cameraLift = -0.10f;
        raymarcher.sinYaw = std::sin(yaw);
        raymarcher.cosYaw = std::cos(yaw);
        raymarcher.sinPitch = std::sin(pitch);
        raymarcher.cosPitch = std::cos(pitch);
    }

    Buffer makeBuffer(const std::vector<float>& values) const
    {
        return device->makeBuffer(std::span<const float> {values},
                                  BufferUsage::Storage);
    }

    Device* device = nullptr;

    std::optional<Buffer> motion;
    std::optional<Buffer> balls;
    std::array<std::optional<Buffer>, 2> pools;
    std::size_t currentPool = 0;
    std::optional<Texture> hits;
    std::optional<Texture> body;
    std::optional<Texture> image;

    LiquidMotionKernel motionKernel;
    LiquidPoolKernel poolKernel;
    LiquidMarchKernel marchKernel;
    LiquidBodyKernel bodyKernel;
    LiquidPictureKernel pictureKernel;
    LiquidUpscaler upscaler;
    bool isSettled = false;
};
} // namespace

MakeASound::OwningPointer<Scene> createLiquidScene()
{
    return EA::makeOwned<LiquidScene>();
}

} // namespace Visualizer
