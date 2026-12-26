#include "ConvolutionReverbEditor.h"

#include "ConvolutionReverbPanel.h"

#include <optional>

namespace MakeASoundExamples
{

struct ConvolutionReverbEditor::Page final : eacp::UI::ComponentHost
{
    static constexpr auto refreshHz = 30;

    explicit Page(ConvolutionReverbPlugin& plugin)
        : panel(plugin)
    {
        setFontPointSize(13.f);
        setRootComponent(panel);
    }

    void startRefreshing()
    {
        panel.refresh();
        timer.emplace([this] { panel.refresh(); }, refreshHz);
    }

    void stopRefreshing() { timer.reset(); }

    ConvolutionReverbPanel panel;
    std::optional<eacp::Threads::Timer> timer;
};

ConvolutionReverbEditor::ConvolutionReverbEditor(
    ConvolutionReverbPlugin& pluginToUse)
    : plugin(pluginToUse)
{
}

ConvolutionReverbEditor::~ConvolutionReverbEditor() = default;

eacp::Graphics::View& ConvolutionReverbEditor::view()
{
    if (page == nullptr)
        page = EA::makeOwned<Page>(plugin);

    return *page;
}

void ConvolutionReverbEditor::onAttached()
{
    view();
    page->startRefreshing();
}

void ConvolutionReverbEditor::onRemoved()
{
    if (page != nullptr)
        page->stopRefreshing();
}

} // namespace MakeASoundExamples
