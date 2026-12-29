#include "SceneSelector.h"

#include "SceneRegistry.h"
#include "SceneShaders.h"

#include <eacp/Text/Text.h>
#include <eacp/UI/Common.h>

#include <cmath>

namespace Visualizer
{
namespace
{
constexpr auto selectorHeight = 40.f;
constexpr auto selectorPadding = 16.f;
constexpr auto selectorDotSpacing = 14.f;
constexpr auto selectorFontSize = 12.f;
constexpr auto selectorBaseline = selectorHeight * 0.5f + 4.f;

float getDotCentre(int index)
{
    return selectorPadding + static_cast<float>(index) * selectorDotSpacing;
}

std::string getSelectorText(int scene, float decibels)
{
    auto text = getScenes()[static_cast<std::size_t>(scene)].name;
    auto rounded = static_cast<int>(std::lround(decibels));

    if (rounded != 0)
        text += (rounded > 0 ? "   +" : "   ") + std::to_string(rounded) + " dB";

    return text;
}

struct SelectorDotsShader final : eacp::GPU::ShaderProgram
{
    SelectorDotsShader() { compile(); }

    void define() override
    {
        using namespace eacp::GPU;

        auto corner = vertexInput(&ScreenVertex::position) * 0.5f + 0.5f;
        auto x = corner.x() * getDotCentre(getNumScenes());
        auto y = corner.y() * selectorHeight;
        auto point = varying(float2(x, y));
        setPosition(float4(x / width * 2.f - 1.f, 1.f - y / height * 2.f, 0.f, 1.f));

        auto getOpacity = [&](int index)
        {
            auto offset = float2(point.x() - getDotCentre(index),
                                 point.y() - selectorHeight * 0.5f);
            auto isShown =
                1.f - clamp(abs(shown - static_cast<float>(index)), 0.f, 1.f);
            auto radius = 2.5f + isShown;
            auto coverage =
                clamp((radius - length(offset)) * pixelScale + 0.5f, 0.f, 1.f);
            return coverage * (0.3f + isShown * 0.55f);
        };

        auto opacity = getOpacity(0);

        for (auto index = 1; index < getNumScenes(); ++index)
            opacity = opacity + getOpacity(index);

        setFragment(float4(1.f, 1.f, 1.f, opacity));
    }

    eacp::GPU::Uniform<eacp::GPU::Float> width;
    eacp::GPU::Uniform<eacp::GPU::Float> height;
    eacp::GPU::Uniform<eacp::GPU::Float> pixelScale;
    eacp::GPU::Uniform<eacp::GPU::Float> shown;

    EACP_SHADER(width, height, pixelScale, shown)
};
} // namespace

struct SceneSelector::Painter
{
    explicit Painter(int sampleCount)
    {
        dots.setVertices(screenQuad);
        dots.prepare(sampleCount,
                     false,
                     eacp::GPU::PrimitiveTopology::Triangles,
                     eacp::GPU::BlendMode::AlphaBlendOntoTransparent);
        label.setSampleCount(sampleCount);
    }

    SelectorDotsShader dots;
    eacp::Text::TextRenderer label {selectorFontSize,
                                    eacp::UI::defaultUIFontFamily()};
};

SceneSelector::SceneSelector()
{
    show(0, 0.f);
}

SceneSelector::~SceneSelector() = default;

void SceneSelector::show(int sceneToShow, float decibelsToShow)
{
    if (sceneToShow == scene && decibelsToShow == decibels)
        return;

    scene = sceneToShow;
    decibels = decibelsToShow;
    text = getSelectorText(scene, decibels);
}

std::optional<int>
    SceneSelector::getSceneAt(const eacp::Graphics::Point& point) const
{
    auto index = static_cast<int>(
        std::lround((point.x - getDotCentre(0)) / selectorDotSpacing));

    if (point.y > selectorHeight || index < 0 || index >= getNumScenes())
        return {};

    return index;
}

void SceneSelector::draw(eacp::GPU::Frame& frame, int sampleCount)
{
    if (painter == nullptr)
        painter = EA::makeOwned<Painter>(sampleCount);

    auto size = frame.logicalSize();
    auto& dots = painter->dots;
    dots.width = size.x;
    dots.height = size.y;
    dots.pixelScale = frame.backingScale();
    dots.shown = static_cast<float>(scene);

    auto& label = painter->label;
    label.setViewport(size, frame.backingScale());
    label.begin();
    label.draw(text,
               {getDotCentre(getNumScenes()), selectorBaseline},
               eacp::Graphics::Color::white(0.55f));

    auto pass = frame.beginPass({.clear = false});
    pass.draw(dots);
    label.flush(pass);
}

void SceneSelector::releaseDeviceResources()
{
    painter.reset();
}

} // namespace Visualizer
