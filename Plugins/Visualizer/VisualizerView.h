#pragma once

#include "AnalysisFeed.h"
#include "VisualizerRenderer.h"

#include <functional>
#include <optional>

namespace Visualizer
{

// Draws a scene from an AudioTap, on every display refresh between start() and stop().
class VisualizerView final : public eacp::GPU::GPUView
{
public:
    explicit VisualizerView(AudioTap& tapToUse);

    // Read once per refresh. The gain is linear and scales the analysis alone.
    std::function<int()> getSceneIndex = [] { return 0; };
    std::function<float()> getGain = [] { return 1.f; };

    // Called after the scene is drawn, with no pass open.
    std::function<void(eacp::GPU::Frame&)> drawOverlay = [](eacp::GPU::Frame&) {};

    void start();
    void stop();

    void update(eacp::Threads::FrameTime frameTime) override;
    void render(eacp::GPU::Frame& frame) override;

    // Steps the picture without a display, for renderToImage().
    void advance(double seconds);

    const std::optional<VisualizerRenderer>& getRenderer() const noexcept;

private:
    void deviceRestored() override;

    AnalysisFeed feed;
    std::optional<VisualizerRenderer> renderer;
    double pendingSeconds = 0.0;
};

} // namespace Visualizer
