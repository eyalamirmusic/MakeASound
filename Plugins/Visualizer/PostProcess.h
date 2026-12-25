#pragma once

#include <MakeASound/GPU/MakeASoundGPU.h>

#include <optional>

namespace Visualizer
{

// Bloom, tone mapping, a vignette and gamma, from a linear-light texture to the
// frame's own target.
class PostProcess
{
public:
    PostProcess(eacp::GPU::Device& deviceToUse, int outputSampleCount);
    ~PostProcess();

    // The brightness scales the result, 1 being all of it.
    void render(eacp::GPU::Frame& frame,
                const eacp::GPU::Texture& scene,
                float brightness);

private:
    struct Shaders;

    void resize(int sceneWidth, int sceneHeight);
    void shrink(eacp::GPU::Frame& frame, const eacp::GPU::Texture& scene);
    void spread(eacp::GPU::Frame& frame);

    eacp::GPU::Device& device;
    MakeASound::OwningPointer<Shaders> shaders;
    MakeASound::Vector<eacp::GPU::Texture> levels;
    int width = 0;
    int height = 0;
};

} // namespace Visualizer
