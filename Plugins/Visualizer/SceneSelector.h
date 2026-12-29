#pragma once

#include <MakeASound/Common/Common.h>

#include <eacp/GPU/GPU.h>

#include <optional>
#include <string>

namespace Visualizer
{

// A dot per scene, then the name of the one shown and the gain, in the top-left corner
// of a VisualizerView.
class SceneSelector
{
public:
    SceneSelector();
    ~SceneSelector();

    void show(int sceneToShow, float decibelsToShow);

    // The point is in points from the view's top-left corner.
    std::optional<int> getSceneAt(const eacp::Graphics::Point& point) const;

    // For VisualizerView::drawOverlay.
    void draw(eacp::GPU::Frame& frame, int sampleCount);

    // Call when the device is restored.
    void releaseDeviceResources();

private:
    struct Painter;

    MakeASound::OwningPointer<Painter> painter;
    std::string text;
    int scene = -1;
    float decibels = 0.f;
};

} // namespace Visualizer
