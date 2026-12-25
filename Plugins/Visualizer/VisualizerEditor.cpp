#include "VisualizerEditor.h"

#include "FallbackMessage.h"
#include "SceneSelector.h"
#include "VisualizerView.h"

#include <MakeASound/Plugin/UI/ResizeGrip.h>

#include <optional>

namespace MakeASoundExamples
{
using namespace eacp::Graphics;

struct VisualizerEditor::Page final : View
{
    static constexpr auto sensitivityStep = 3.f;

    explicit Page(VisualizerEditor& editorToUse)
        : editor(editorToUse)
        , plugin(editorToUse.plugin)
    {
        setHandlesMouseEvents(true);
        setGrabsFocusOnMouseDown(true);

        if (!eacp::GPU::Device::shared().isValid())
        {
            fallback = Visualizer::makeFallbackMessage();
            addSubview(*fallback);
            return;
        }

        picture.emplace(plugin.audioTap);
        picture->setIgnoresMouseEvents(true);
        picture->getSceneIndex = [this] { return getSceneIndex(); };
        picture->getGain = [this] { return plugin.params.sensitivity.gain(); };
        picture->onDeviceRestored = [this] { selector.releaseDeviceResources(); };
        picture->drawOverlay = [this](eacp::GPU::Frame& frame)
        {
            selector.show(getSceneIndex(), plugin.params.sensitivity.decibels());
            selector.draw(frame, picture->sampleCount());
        };

        addSubview(*picture);
    }

    void start()
    {
        if (picture)
            picture->start();

        if (ResizeGrip::isWantedBy(editor))
        {
            grip.emplace(editor);
            addSubview(*grip);
            resized();
        }
    }

    void stop()
    {
        if (picture)
            picture->stop();

        grip.reset();
    }

    void resized() override
    {
        auto bounds = getLocalBounds();

        if (fallback != nullptr)
            fallback->setBounds(bounds);

        if (picture)
            picture->setBounds(bounds);

        if (grip)
            grip->setBounds(ResizeGrip::cornerOf(bounds));
    }

    void mouseDown(const MouseEvent& event) override
    {
        if (event.button != MouseButton::Left)
            return;

        if (auto scene = selector.getSceneAt(event.pos))
            setSceneIndex(*scene);
        else
            stepScene(1);
    }

    void keyDown(const KeyEvent& event) override
    {
        switch (event.keyCode)
        {
            case KeyCode::LeftArrow:
                return stepScene(-1);
            case KeyCode::RightArrow:
                return stepScene(1);
            case KeyCode::UpArrow:
                return stepSensitivity(sensitivityStep);
            case KeyCode::DownArrow:
                return stepSensitivity(-sensitivityStep);
            default:
                break;
        }

        if (!editor.forwardUnhandledKey(event))
            passKeyOn();
    }

    void keyUp(const KeyEvent& event) override
    {
        if (!editor.forwardUnhandledKey(event))
            passKeyOn();
    }

    int getSceneIndex() const { return plugin.params.visualizer.getIndex(); }

    void setSceneIndex(int index)
    {
        setByUser(plugin.params.visualizer, static_cast<float>(index));
    }

    void stepScene(int step)
    {
        auto count = Visualizer::getNumScenes();
        setSceneIndex((getSceneIndex() + step + count) % count);
    }

    void stepSensitivity(float step)
    {
        auto& sensitivity = plugin.params.sensitivity;
        setByUser(sensitivity, sensitivity.get() + step);
    }

    void setByUser(Parameter& parameter, float value)
    {
        auto* host = plugin.hostEditListener();

        if (host != nullptr)
            host->beginParameterEdit(parameter.index());

        parameter.setValue(value);

        if (host != nullptr)
        {
            host->performParameterEdit(parameter.index(), parameter.getNormalized());
            host->endParameterEdit(parameter.index());
        }
    }

    VisualizerEditor& editor;
    VisualizerPlugin& plugin;

    OwningPointer<View> fallback;
    Visualizer::SceneSelector selector;
    std::optional<Visualizer::VisualizerView> picture;
    std::optional<ResizeGrip> grip;
};

VisualizerEditor::VisualizerEditor(VisualizerPlugin& pluginToUse)
    : plugin(pluginToUse)
{
}

VisualizerEditor::~VisualizerEditor() = default;

View& VisualizerEditor::view()
{
    if (page == nullptr)
        page = EA::makeOwned<Page>(*this);

    return *page;
}

EditorConstraints VisualizerEditor::constraints() const
{
    return {.resizable = true, .minimum = {360, 220}, .maximum = {8192, 8192}};
}

void VisualizerEditor::onAttached()
{
    view();
    page->start();
}

void VisualizerEditor::onRemoved()
{
    if (page != nullptr)
        page->stop();
}

} // namespace MakeASoundExamples
