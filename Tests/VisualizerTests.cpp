#include "../Plugins/Visualizer/Snapshot/HeadlessVisualizer.h"
#include "../Plugins/Visualizer/VisualizerEditor.h"

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace VisualizerTests
{
using namespace nano;
using namespace Visualizer;

namespace
{
bool canDraw()
{
    auto& device = eacp::GPU::Device::shared();
    return device.isValid() && device.supportsReadback();
}

float getBrightest(const eacp::Graphics::Image& image)
{
    auto brightest = 0.f;

    for (auto y = 0; y < image.height(); ++y)
        for (auto x = 0; x < image.width(); ++x)
        {
            auto pixel = image.at(x, y);
            brightest = std::max({brightest, pixel.r, pixel.g, pixel.b});
        }

    return brightest;
}

float getBrightestWithin(const eacp::Graphics::Image& image,
                         const eacp::Graphics::Rect& area)
{
    auto brightest = 0.f;

    for (auto y = static_cast<int>(area.y); y < static_cast<int>(area.bottom()); ++y)
        for (auto x = static_cast<int>(area.x); x < static_cast<int>(area.right());
             ++x)
        {
            auto pixel = image.at(x, y);
            brightest = std::max({brightest, pixel.r, pixel.g, pixel.b});
        }

    return brightest;
}

float getLargestDifference(const eacp::Graphics::Image& first,
                           const eacp::Graphics::Image& second)
{
    if (first.width() != second.width() || first.height() != second.height())
        return 1.f;

    auto largest = 0.f;

    for (auto y = 0; y < first.height(); ++y)
        for (auto x = 0; x < first.width(); ++x)
        {
            auto a = first.at(x, y);
            auto b = second.at(x, y);
            largest = std::max({largest,
                                std::abs(a.r - b.r),
                                std::abs(a.g - b.g),
                                std::abs(a.b - b.b)});
        }

    return largest;
}

bool isFiniteHalf(std::uint16_t bits)
{
    constexpr auto exponent = 0x7c00;
    return (bits & exponent) != exponent;
}

bool isFinite(const eacp::GPU::Texture& halfFloats)
{
    auto numValues = static_cast<std::size_t>(halfFloats.width())
                     * static_cast<std::size_t>(halfFloats.height()) * 4;
    auto values = std::vector<std::uint16_t>(numValues, 0x7c00);
    halfFloats.read(values.data());
    return std::all_of(values.begin(), values.end(), isFiniteHalf);
}

MakeASound::Buffer makeRamp(int numSamples, float first)
{
    auto buffer = MakeASound::Buffer {2, numSamples};

    for (auto channel: buffer)
        for (auto i = 0; i < numSamples; ++i)
            channel[i] = first + static_cast<float>(i);

    return buffer;
}

std::vector<float> readAll(AudioTap& tap, std::int64_t& position)
{
    auto values = std::vector<float> {};
    tap.read(position,
             [&](MakeASound::ConstChannel samples)
             { values.insert(values.end(), samples.begin(), samples.end()); });
    return values;
}

auto tScenes = test("Visualizer/drawsEverySceneAtTwoSizes") = []
{
    if (!canDraw())
        return;

    struct Size
    {
        int width;
        int height;
    };

    for (auto scene = 0; scene < getNumScenes(); ++scene)
        for (auto size: {Size {320, 180}, Size {150, 260}})
        {
            constexpr auto scale = 1.5f;
            auto visualizer =
                HeadlessVisualizer {scene, size.width, size.height, scale};
            auto image = visualizer.playMusic(0.7);

            check(image.width() == static_cast<int>(size.width * scale));
            check(image.height() == static_cast<int>(size.height * scale));
            check(getBrightest(image) > 0.2f);

            auto& renderer = visualizer.getView().getRenderer();
            check(renderer.has_value() && renderer->isValid());
            check(isFinite(*renderer->getSceneTexture()));
        }
};

auto tRedraw = test("Visualizer/drawsTheSameImageWhenNoTimePasses") = []
{
    if (!canDraw())
        return;

    constexpr auto tolerance = 2.f / 255.f;

    for (auto scene = 0; scene < getNumScenes(); ++scene)
    {
        auto visualizer = HeadlessVisualizer {scene, 320, 180, 1.f};
        auto image = visualizer.playMusic(0.7);

        check(getBrightest(image) > 0.2f);
        check(getLargestDifference(image, visualizer.drawAgain()) <= tolerance);
    }
};

auto tEditor = test("Visualizer/editorDrawsItsSelectorOverTheScene") = []
{
    auto plugin = MakeASoundExamples::VisualizerPlugin {};
    auto editor = plugin.createEditor();
    auto& view = editor->view();
    view.setBounds({0.f, 0.f, 400.f, 240.f});
    view.resized();
    editor->onAttached();
    view.renderToImage(1.f);

    check(view.getSubviews().size() == 1);

    if (canDraw())
    {
        // The scene is still black: it fades in with time, and none has passed.
        auto image = view.getSubviews()[0]->renderToImage(1.f);
        auto shownDot = getBrightestWithin(image, {15.f, 19.f, 2.f, 2.f});
        auto otherDot = getBrightestWithin(image, {29.f, 19.f, 2.f, 2.f});

        check(image.width() == 400 && image.height() == 240);
        check(shownDot > 0.8f);
        check(otherDot > 0.25f && otherDot < 0.4f);
        check(getBrightestWithin(image, {72.f, 10.f, 60.f, 20.f}) > 0.35f);
        check(getBrightestWithin(image, {0.f, 40.f, 400.f, 200.f}) < 0.05f);
    }

    editor->onRemoved();
};

auto tEditorMouse = test("Visualizer/editorPicksTheSceneClicked") = []
{
    auto plugin = MakeASoundExamples::VisualizerPlugin {};
    auto editor = plugin.createEditor();
    auto& view = editor->view();
    view.setBounds({0.f, 0.f, 400.f, 240.f});

    auto clickAt = [&](eacp::Graphics::Point point)
    {
        auto event = eacp::Graphics::MouseEvent {};
        event.pos = point;
        view.mouseDown(event);
        return plugin.params.visualizer.getIndex();
    };

    check(clickAt({44.f, 20.f}) == 2);

    for (auto scene = 3; scene < getNumScenes(); ++scene)
        check(clickAt({200.f, 150.f}) == scene);

    check(clickAt({200.f, 150.f}) == 0);
};

auto tResize = test("Visualizer/followsAResize") = []
{
    if (!canDraw())
        return;

    auto visualizer = HeadlessVisualizer {0, 200, 120, 1.f};
    visualizer.playMusic(0.4);
    visualizer.getView().setBounds({0.f, 0.f, 310.f, 90.f});
    auto image = visualizer.playMusic(0.1);

    check(image.width() == 310);
    check(image.height() == 90);
    check(getBrightest(image) > 0.2f);
};

auto tDecay = test("Visualizer/decaysWhenTheAudioStops") = []
{
    if (!canDraw())
        return;

    auto visualizer = HeadlessVisualizer {0, 320, 180, 1.f};
    visualizer.playMusic(0.7);

    auto readOverall = [&]
    {
        auto energies =
            std::vector<float>(MakeASound::GPUSpectrumAnalyzer::numEnergies, 1.f);
        auto& analyzer = visualizer.getView().getRenderer()->getAnalyzer();
        analyzer.getEnergies().read(
            energies.data(),
            static_cast<std::int64_t>(energies.size() * sizeof(float)));
        return energies.back();
    };

    auto whilePlaying = readOverall();
    visualizer.playNothing(3.0);

    check(whilePlaying > 0.05f);
    check(readOverall() < whilePlaying * 0.05f);
};

auto tTap = test("Visualizer/tapServesSeveralReaders") = []
{
    auto tap = AudioTap {};
    auto first = tap.getPosition();

    tap.push(makeRamp(3, 1.f));
    auto second = tap.getPosition();
    tap.push(makeRamp(2, 10.f));

    check(readAll(tap, first) == std::vector<float> {1.f, 2.f, 3.f, 10.f, 11.f});
    check(readAll(tap, second) == std::vector<float> {10.f, 11.f});
    check(readAll(tap, first).empty());
};
} // namespace
} // namespace VisualizerTests
