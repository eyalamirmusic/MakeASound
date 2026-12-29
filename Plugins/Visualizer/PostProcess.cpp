#include "PostProcess.h"

#include "SceneShaders.h"

#include <algorithm>

namespace Visualizer
{
namespace
{
using namespace eacp::GPU;

constexpr auto maxBloomLevels = 6;
constexpr auto smallestBloomSide = 8;

constexpr auto bloomThreshold = 0.55f;
constexpr auto bloomKnee = 0.45f;
constexpr auto bloomSpread = 0.85f;
constexpr auto bloomAmount = 0.16f;
constexpr auto brightestInput = 32.f;

constexpr auto linearClamp =
    TextureSampling {TextureFilter::Linear, TextureAddressMode::Clamp};

struct BloomShrinkShader final : ShaderProgram
{
    BloomShrinkShader()
    {
        source.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));

        auto at = [&](float x, float y)
        {
            auto offset = float2(texelWidth * x, texelHeight * y);
            return clamp(sample(source, uv + offset).xyz(), 0.f, brightestInput);
        };

        auto centre = at(-1.f, -1.f) + at(1.f, -1.f) + at(-1.f, 1.f) + at(1.f, 1.f);
        auto corners = at(-2.f, -2.f) + at(2.f, -2.f) + at(-2.f, 2.f) + at(2.f, 2.f);
        auto sides = at(0.f, -2.f) + at(0.f, 2.f) + at(-2.f, 0.f) + at(2.f, 0.f);

        auto colour = centre * 0.125f + corners * 0.03125f + sides * 0.0625f
                      + at(0.f, 0.f) * 0.125f;

        auto brightness = max(max(colour.x(), colour.y()), colour.z());
        auto rising = clamp(brightness - threshold + knee, 0.f, knee * 2.f);
        auto soft = rising * rising / (knee * 4.f + 0.0001f);
        auto kept = max(soft, brightness - threshold) / max(brightness, 0.0001f);

        setFragment(float4(colour * kept, 1.f));
    }

    Uniform<Texture2D> source;
    Uniform<Float> texelWidth;
    Uniform<Float> texelHeight;
    Uniform<Float> threshold;
    Uniform<Float> knee;

    EACP_SHADER(source, texelWidth, texelHeight, threshold, knee)
};

struct BloomSpreadShader final : ShaderProgram
{
    BloomSpreadShader()
    {
        source.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));

        auto at = [&](float x, float y)
        {
            auto offset = float2(texelWidth * x, texelHeight * y);
            return sample(source, uv + offset).xyz();
        };

        auto corners = at(-1.f, -1.f) + at(1.f, -1.f) + at(-1.f, 1.f) + at(1.f, 1.f);
        auto sides = at(0.f, -1.f) + at(0.f, 1.f) + at(-1.f, 0.f) + at(1.f, 0.f);
        auto colour = (corners + sides * 2.f + at(0.f, 0.f) * 4.f) * (1.f / 16.f);

        setFragment(float4(colour * amount, 1.f));
    }

    Uniform<Texture2D> source;
    Uniform<Float> texelWidth;
    Uniform<Float> texelHeight;
    Uniform<Float> amount;

    EACP_SHADER(source, texelWidth, texelHeight, amount)
};

struct CompositeShader final : ShaderProgram
{
    CompositeShader()
    {
        scene.sampling = linearClamp;
        bloom.sampling = linearClamp;
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto centred = varying(position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));

        auto light = clamp(sample(scene, uv).xyz(), 0.f, brightestInput)
                     + sample(bloom, uv).xyz() * bloomAmount;

        auto fromCentre = dot(centred, centred);
        auto vignette = 1.f - smoothstep(0.5f, 2.2f, fromCentre) * 0.45f;

        auto mapped = getToneMapped(light * vignette * brightness);
        auto encoded = pow(mapped, 1.f / 2.2f);
        auto dither = (getHash(fragmentCoordinate().xy()) - 0.5f) * (1.5f / 255.f);

        setFragment(float4(clamp(encoded + dither, 0.f, 1.f), 1.f));
    }

    static Float3 getToneMapped(const Float3& light)
    {
        auto x = light * 0.8f;
        return clamp(
            (x * (x * 2.51f + 0.03f)) / (x * (x * 2.43f + 0.59f) + 0.14f), 0.f, 1.f);
    }

    Uniform<Texture2D> scene;
    Uniform<Texture2D> bloom;
    Uniform<Float> brightness;

    EACP_SHADER(scene, bloom, brightness)
};

RenderPipelineDescriptor getBloomPipeline(bool adding)
{
    auto descriptor = RenderPipelineDescriptor {};
    descriptor.colorFormat = PixelFormat::RGBA16Float;
    descriptor.blendMode = adding ? BlendMode::Additive : BlendMode::None;
    return descriptor;
}
} // namespace

struct PostProcess::Shaders
{
    explicit Shaders(int outputSampleCount)
    {
        shrink.setVertices(screenQuad);
        shrink.prepare(getBloomPipeline(false));

        spread.setVertices(screenQuad);
        spread.prepare(getBloomPipeline(true));

        composite.setVertices(screenQuad);
        composite.prepare(outputSampleCount);
    }

    BloomShrinkShader shrink;
    BloomSpreadShader spread;
    CompositeShader composite;
};

PostProcess::PostProcess(Device& deviceToUse, int outputSampleCount)
    : device(deviceToUse)
    , shaders(EA::makeOwned<Shaders>(outputSampleCount))
{
}

PostProcess::~PostProcess() = default;

void PostProcess::render(Frame& frame, const Texture& scene, float brightness)
{
    resize(scene.width(), scene.height());
    shrink(frame, scene);
    spread(frame);

    auto& composite = shaders->composite;
    composite.scene = scene;
    composite.bloom = levels[0];
    composite.brightness = brightness;

    auto pass = frame.beginPass();
    pass.draw(composite);
}

void PostProcess::resize(int sceneWidth, int sceneHeight)
{
    if (sceneWidth == width && sceneHeight == height)
        return;

    width = sceneWidth;
    height = sceneHeight;
    levels.clear();

    auto descriptor = TextureDescriptor {};
    descriptor.format = TextureFormat::RGBA16Float;
    descriptor.renderTarget = true;
    descriptor.width = width;
    descriptor.height = height;

    do
    {
        descriptor.width = std::max(descriptor.width / 2, 1);
        descriptor.height = std::max(descriptor.height / 2, 1);
        levels.add(device.makeTexture(descriptor));
    } while (levels.size() < maxBloomLevels
             && std::min(descriptor.width, descriptor.height)
                    >= 2 * smallestBloomSide);
}

void PostProcess::shrink(Frame& frame, const Texture& scene)
{
    auto& shader = shaders->shrink;
    auto* source = &scene;
    shader.threshold = bloomThreshold;
    shader.knee = bloomKnee;

    for (auto& level: levels)
    {
        shader.source = *source;
        shader.texelWidth = 1.f / static_cast<float>(source->width());
        shader.texelHeight = 1.f / static_cast<float>(source->height());

        auto pass = frame.beginPass(level);
        pass.draw(shader);

        shader.threshold = 0.f;
        shader.knee = 0.f;
        source = &level;
    }
}

void PostProcess::spread(Frame& frame)
{
    auto& shader = shaders->spread;
    shader.amount = bloomSpread;

    for (auto index = levels.size() - 1; index > 0; --index)
    {
        auto& source = levels[index];
        shader.source = source;
        shader.texelWidth = 1.f / static_cast<float>(source.width());
        shader.texelHeight = 1.f / static_cast<float>(source.height());

        auto pass = frame.beginPass(levels[index - 1], {.clear = false});
        pass.draw(shader);
    }
}

} // namespace Visualizer
