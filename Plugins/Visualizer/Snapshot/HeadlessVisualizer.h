#pragma once

#include "../VisualizerView.h"
#include "SyntheticMusic.h"

#include <eacp/Graphics/Image/Image.h>

namespace Visualizer
{

// The editor's own view at 60 frames a second, without a window or a host.
class HeadlessVisualizer
{
public:
    // The size is in points and the scale in pixels per point.
    HeadlessVisualizer(int scene, int width, int height, float scaleToUse);

    // Draws every frame in between and returns the last. At least one frame.
    eacp::Graphics::Image playMusic(double seconds);
    eacp::Graphics::Image playNothing(double seconds);

    // The last frame, with no time passed since.
    eacp::Graphics::Image drawAgain();

    VisualizerView& getView() noexcept { return view; }

private:
    eacp::Graphics::Image play(double seconds, bool withMusic);

    AudioTap tap;
    SyntheticMusic music;
    MakeASound::Buffer block;
    VisualizerView view;
    float scale;
};

} // namespace Visualizer
