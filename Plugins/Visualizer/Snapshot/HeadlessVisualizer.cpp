#include "HeadlessVisualizer.h"

#include <algorithm>
#include <cmath>

namespace Visualizer
{
namespace
{
constexpr auto snapshotSampleRate = 48000.0;
constexpr auto framesPerSecond = 60;
constexpr auto samplesPerFrame = 800;
} // namespace

HeadlessVisualizer::HeadlessVisualizer(int scene,
                                       int width,
                                       int height,
                                       float scaleToUse)
    : music(snapshotSampleRate)
    , block(2, samplesPerFrame)
    , view(tap)
    , scale(scaleToUse)
{
    tap.setSampleRate(snapshotSampleRate);
    view.setBounds(
        {0.f, 0.f, static_cast<float>(width), static_cast<float>(height)});
    view.getSceneIndex = [scene] { return scene; };
}

eacp::Graphics::Image HeadlessVisualizer::playMusic(double seconds)
{
    return play(seconds, true);
}

eacp::Graphics::Image HeadlessVisualizer::playNothing(double seconds)
{
    return play(seconds, false);
}

eacp::Graphics::Image HeadlessVisualizer::drawAgain()
{
    return view.renderToImage(scale);
}

eacp::Graphics::Image HeadlessVisualizer::play(double seconds, bool withMusic)
{
    auto image = eacp::Graphics::Image {};
    auto numFrames =
        std::max(static_cast<int>(std::lround(seconds * framesPerSecond)), 1);

    for (auto frame = 0; frame < numFrames; ++frame)
    {
        if (withMusic)
        {
            music.render(block);
            tap.push(block);
        }

        view.advance(1.0 / framesPerSecond);
        image = view.renderToImage(scale);
    }

    return image;
}

} // namespace Visualizer
