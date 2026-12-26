#pragma once

#include "ConvolutionReverbPlugin.h"

namespace MakeASoundExamples
{

class ConvolutionReverbEditor final : public Editor
{
public:
    explicit ConvolutionReverbEditor(ConvolutionReverbPlugin& pluginToUse);
    ~ConvolutionReverbEditor() override;

    eacp::Graphics::View& view() override;
    EditorSize initialSize() const override { return {480, 260}; }

    void onAttached() override;
    void onRemoved() override;

private:
    struct Page;

    ConvolutionReverbPlugin& plugin;
    OwningPointer<Page> page;
};

} // namespace MakeASoundExamples
