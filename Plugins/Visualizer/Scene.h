#pragma once

#include <MakeASound/GPU/MakeASoundGPU.h>

namespace Visualizer
{

// What every scene draws into: linear light in RGBA16Float, cleared to black, with a
// depth buffer. Bloom, tone mapping, the vignette and gamma follow.
struct SceneTarget
{
    // For ShaderProgram::prepare. Additive adds colour * alpha. Without depthTested
    // the depth buffer is neither read nor written.
    eacp::GPU::RenderPipelineDescriptor
        getPipeline(eacp::GPU::BlendMode blend = eacp::GPU::BlendMode::None,
                    bool depthTested = false) const;

    int sampleCount = 1;
};

struct SceneFrame
{
    float getAspect() const noexcept
    {
        return static_cast<float>(width) / static_cast<float>(height);
    }

    // Encoded for this frame already. Every buffer of it can be read on the GPU.
    const MakeASound::GPUSpectrumAnalyzer& analyzer;

    // GPUSpectrumAnalyzer::getEnergies(): low, mid, high and overall, from 0 to 1.
    const eacp::GPU::Buffer& energies;

    // In seconds. The delta is 0 when a frame is drawn again, and at most 0.1.
    float time = 0.f;
    float delta = 0.f;

    // Of the target, in pixels.
    int width = 1;
    int height = 1;

    // Pixels per point, for line widths and point sizes.
    float pixelScale = 1.f;
};

// One visualizer. Message thread only. Its device and analyzer outlive it; a restored
// device gets a new scene.
class Scene
{
public:
    virtual ~Scene() = default;

    // Once, before the first frame: compile, allocate and bind.
    virtual void prepare(eacp::GPU::Device& device,
                         const MakeASound::GPUSpectrumAnalyzer& analyzer,
                         const SceneTarget& target) = 0;

    // Records into the serial pass the analyzer was encoded in, before draw().
    virtual void compute(eacp::GPU::ComputePass& pass, const SceneFrame& frame)
    {
        (void) pass;
        (void) frame;
    }

    virtual void draw(eacp::GPU::RenderPass& pass, const SceneFrame& frame) = 0;
};

} // namespace Visualizer
