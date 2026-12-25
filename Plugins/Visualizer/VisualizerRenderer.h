#pragma once

#include "PostProcess.h"
#include "SceneRegistry.h"

#include <optional>

namespace Visualizer
{

// The analyzer, the scenes and the post-processing they share, of one view. After the
// device is restored, make a new one.
class VisualizerRenderer
{
public:
    explicit VisualizerRenderer(
        int outputSampleCount,
        eacp::GPU::Device& deviceToUse = eacp::GPU::Device::shared());
    ~VisualizerRenderer();

    bool isValid() const noexcept;

    MakeASound::GPUSpectrumAnalyzer& getAnalyzer() noexcept { return analyzer; }
    const MakeASound::GPUSpectrumAnalyzer& getAnalyzer() const noexcept
    {
        return analyzer;
    }

    // Analyzes the samples added so far, then draws the scene into the frame. The
    // delta is in seconds.
    void render(eacp::GPU::Frame& frame, int sceneIndex, float delta);

    // The last scene drawn, in linear light before the post-processing.
    const std::optional<eacp::GPU::Texture>& getSceneTexture() const noexcept;

private:
    Scene& getScene(int index);
    void resize(const eacp::GPU::Frame& frame);

    eacp::GPU::Device& device;
    SceneTarget target;
    MakeASound::GPUSpectrumAnalyzer analyzer;
    PostProcess postProcess;
    MakeASound::Vector<MakeASound::OwningPointer<Scene>> scenes;
    std::optional<eacp::GPU::Texture> sceneTexture;

    int currentScene = -1;
    float sceneScale = 1.f;
    double time = 0.0;
    double sceneSeconds = 0.0;
};

} // namespace Visualizer
