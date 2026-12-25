#include "VisualizerRenderer.h"

#include <algorithm>
#include <cmath>

namespace Visualizer
{
namespace
{
using namespace eacp::GPU;

constexpr auto preferredSampleCount = 4;
constexpr auto mostScenePixels = 6.0e6f;
constexpr auto fadeInSeconds = 0.35;

MakeASound::GPUSpectrumOptions getAnalyzerOptions()
{
    return {.minFrequency = 30.0,
            .maxFrequency = 16000.0,
            .minDecibels = -78.0,
            .maxDecibels = -14.0,
            .releaseSeconds = 0.22};
}

float getFadeIn(double seconds)
{
    auto progress = static_cast<float>(std::min(seconds / fadeInSeconds, 1.0));
    return progress * progress * (3.f - 2.f * progress);
}
} // namespace

RenderPipelineDescriptor SceneTarget::getPipeline(BlendMode blend,
                                                  bool depthTested) const
{
    auto descriptor = RenderPipelineDescriptor {};
    descriptor.colorFormat = PixelFormat::RGBA16Float;
    descriptor.sampleCount = sampleCount;
    descriptor.blendMode = blend;
    descriptor.depth = true;
    descriptor.depthWrite = depthTested;
    descriptor.depthCompare =
        depthTested ? DepthCompare::LessEqual : DepthCompare::Always;
    return descriptor;
}

VisualizerRenderer::VisualizerRenderer(int outputSampleCount, Device& deviceToUse)
    : device(deviceToUse)
    , target {device.supportsSampleCount(preferredSampleCount) ? preferredSampleCount
                                                               : 1}
    , analyzer(getAnalyzerOptions(), device)
    , postProcess(device, outputSampleCount)
{
    scenes.resize(getNumScenes());
}

VisualizerRenderer::~VisualizerRenderer() = default;

bool VisualizerRenderer::isValid() const noexcept
{
    return device.isValid() && analyzer.isValid();
}

const std::optional<Texture>& VisualizerRenderer::getSceneTexture() const noexcept
{
    return sceneTexture;
}

void VisualizerRenderer::render(Frame& frame, int sceneIndex, float delta)
{
    resize(frame);

    if (sceneIndex != currentScene)
    {
        currentScene = sceneIndex;
        sceneSeconds = 0.0;
    }

    time += delta;
    sceneSeconds += delta;

    auto& scene = getScene(sceneIndex);
    auto sceneFrame = SceneFrame {.analyzer = analyzer,
                                  .energies = analyzer.getEnergies(),
                                  .time = static_cast<float>(time),
                                  .delta = delta,
                                  .width = sceneTexture->width(),
                                  .height = sceneTexture->height(),
                                  .pixelScale = frame.backingScale() * sceneScale};

    {
        auto pass = frame.beginCompute("Analysis");
        analyzer.encode(pass, delta);
        scene.compute(pass, sceneFrame);
    }

    {
        auto pass = frame.beginPass(*sceneTexture, {.label = "Scene"});
        scene.draw(pass, sceneFrame);
    }

    postProcess.render(frame, *sceneTexture, getFadeIn(sceneSeconds));
}

Scene& VisualizerRenderer::getScene(int index)
{
    auto& scene = scenes[index];

    if (scene == nullptr)
    {
        scene = getScenes()[static_cast<std::size_t>(index)].create();
        scene->prepare(device, analyzer, target);
    }

    return *scene;
}

void VisualizerRenderer::resize(const Frame& frame)
{
    auto pixels = frame.pixelSize();
    sceneScale = std::min(
        1.f, std::sqrt(mostScenePixels / std::max(pixels.x * pixels.y, 1.f)));

    auto width = std::max(static_cast<int>(std::lround(pixels.x * sceneScale)), 1);
    auto height = std::max(static_cast<int>(std::lround(pixels.y * sceneScale)), 1);

    if (sceneTexture && sceneTexture->width() == width
        && sceneTexture->height() == height)
        return;

    auto descriptor = TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = TextureFormat::RGBA16Float;
    descriptor.renderTarget = true;
    descriptor.depth = true;
    descriptor.sampleCount = target.sampleCount;
    sceneTexture.emplace(device.makeTexture(descriptor));
}

} // namespace Visualizer
