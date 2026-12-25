#include "VisualizerView.h"

#include <algorithm>
#include <utility>

namespace Visualizer
{
namespace
{
constexpr auto longestStep = 0.1;
} // namespace

VisualizerView::VisualizerView(AudioTap& tapToUse)
    : feed(tapToUse)
{
    setSampleCount(1);
}

void VisualizerView::deviceRestored()
{
    renderer.reset();
}

void VisualizerView::start()
{
    feed.restart();
    pendingSeconds = 0.0;
    setContinuous(true);
}

void VisualizerView::stop()
{
    setContinuous(false);
}

void VisualizerView::update(eacp::Threads::FrameTime frameTime)
{
    advance(frameTime.delta);
}

void VisualizerView::advance(double seconds)
{
    pendingSeconds = std::min(pendingSeconds + std::max(seconds, 0.0), longestStep);
}

void VisualizerView::render(eacp::GPU::Frame& frame)
{
    if (!frame.isValid())
        return;

    if (!renderer)
        renderer.emplace(sampleCount());

    if (!renderer->isValid())
    {
        frame.beginPass();
        return;
    }

    auto delta = std::exchange(pendingSeconds, 0.0);
    feed.feed(renderer->getAnalyzer(), delta, getGain());

    auto sceneIndex = std::clamp(getSceneIndex(), 0, getNumScenes() - 1);
    renderer->render(frame, sceneIndex, static_cast<float>(delta));
    drawOverlay(frame);
}

const std::optional<VisualizerRenderer>& VisualizerView::getRenderer() const noexcept
{
    return renderer;
}

} // namespace Visualizer
