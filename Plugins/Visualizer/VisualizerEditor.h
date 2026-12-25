#pragma once

#include "VisualizerPlugin.h"

namespace MakeASoundExamples
{

// The visualizer, with a small selector over it. A click or the left and right arrows
// change the scene, the up and down arrows the sensitivity.
class VisualizerEditor final : public Editor
{
public:
    explicit VisualizerEditor(VisualizerPlugin& pluginToUse);
    ~VisualizerEditor() override;

    eacp::Graphics::View& view() override;

    EditorSize initialSize() const override { return {900, 520}; }
    EditorConstraints constraints() const override;

    void onAttached() override;
    void onRemoved() override;

private:
    struct Page;

    VisualizerPlugin& plugin;
    OwningPointer<Page> page;
};

} // namespace MakeASoundExamples
