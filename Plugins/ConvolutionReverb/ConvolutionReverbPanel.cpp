#include "ConvolutionReverbPanel.h"

#include "BuiltInIRs.h"

#include <eacp/Core/App/FilePicker.h>

#include <array>
#include <cstdio>

namespace MakeASoundExamples
{
namespace
{
constexpr auto pagePadding = 16.f;
constexpr auto rowHeight = 28.f;
constexpr auto rowGap = 10.f;
constexpr auto audioFileExtensions = "wav;flac;aif;aiff";

std::string describeResponse(const Convolution::ImpulseResponseInfo& info)
{
    auto channels = info.numChannels == 1   ? std::string {"mono"}
                    : info.numChannels == 2 ? std::string {"stereo"}
                                            : std::to_string(info.numChannels)
                                                  + " channels, first two used";

    auto numbers = std::array<char, 64> {};
    std::snprintf(numbers.data(),
                  numbers.size(),
                  ", %.2f s, %g kHz",
                  info.numSamplesUsed / info.sampleRate,
                  info.sampleRate / 1000.0);
    return channels + numbers.data();
}
} // namespace

ConvolutionReverbPanel::ConvolutionReverbPanel(ConvolutionReverbPlugin& pluginToUse)
    : plugin(pluginToUse)
    , mix(pluginToUse, pluginToUse.params.mix)
    , outputGain(pluginToUse, pluginToUse.params.outputGain)
{
    title.setFontSize(18.f);
    title.setFontStyle(eacp::UI::FontStyle::Bold);
    status.setThemeColour(eacp::UI::ThemeKeys::dimText);

    previous.onClick = [this] { stepResponse(-1); };
    next.onClick = [this] { stepResponse(1); };
    load.onClick = [this] { chooseFile(); };
    responses.onChange = [this](int index) { selectItem(index); };
    bypass.onChange = [this](bool on) { setBypassed(on); };

    addChildren(
        {title, previous, responses, next, load, status, mix, outputGain, bypass});
    refresh();
}

void ConvolutionReverbPanel::refresh()
{
    refreshResponses();
    mix.refresh();
    outputGain.refresh();
    bypass.setChecked(plugin.params.bypass.isOn());

    auto text = describeStatus();

    if (text != status.getText())
        status.setText(std::move(text));
}

void ConvolutionReverbPanel::paint(eacp::UI::Graphics& g)
{
    g.fillAll(getHostTheme().get(eacp::UI::ThemeKeys::background));
}

void ConvolutionReverbPanel::resized()
{
    auto area = getLocalBounds().inset(pagePadding, pagePadding);

    auto takeRow = [&area]
    {
        auto row = area.removeFromTop(rowHeight);
        area.removeFromTop(rowGap);
        return row;
    };

    title.setBounds(takeRow());

    auto chooser = takeRow();
    previous.setBounds(chooser.removeFromLeft(rowHeight));
    chooser.removeFromLeft(6.f);
    load.setBounds(chooser.removeFromRight(100.f));
    chooser.removeFromRight(6.f);
    next.setBounds(chooser.removeFromRight(rowHeight));
    chooser.removeFromRight(6.f);
    responses.setBounds(chooser);

    status.setBounds(takeRow());
    mix.setBounds(takeRow());
    outputGain.setBounds(takeRow());
    bypass.setBounds(takeRow().removeFromLeft(100.f));
}

bool ConvolutionReverbPanel::isInterestedInFileDrop(const Vector<std::string>& files)
{
    return files.size() == 1
           && FilePath {files[0]}.hasExtension(audioFileExtensions);
}

void ConvolutionReverbPanel::filesDropped(const Vector<std::string>& files,
                                          eacp::UI::Point)
{
    loadFile(files[0]);
}

void ConvolutionReverbPanel::stepResponse(int step)
{
    auto count = responses.getNumItems();
    auto selected = responses.getSelectedIndex();

    if (selected < 0)
        selected = step > 0 ? -1 : 0;

    responses.setSelectedIndex((selected + step + count) % count, true);
}

void ConvolutionReverbPanel::chooseFile()
{
    auto options = eacp::Apps::FilePickerOptions {};
    options.title = "Load an impulse response";
    options.allowedExtensions = {"wav", "flac", "aif", "aiff"};

    eacp::Apps::chooseFileAsync(
        options,
        [panel = eacp::UI::SafePointer<ConvolutionReverbPanel> {this}](
            const std::optional<std::string>& path)
        {
            if (panel.get() != nullptr && path)
                panel->loadFile(*path);
        });
}

void ConvolutionReverbPanel::loadFile(const std::string& path)
{
    plugin.selectFile(FilePath {path});
    refresh();
}

void ConvolutionReverbPanel::selectItem(int index)
{
    auto builtInIRs = ConvolutionReverb::getBuiltInIRs();

    if (index >= 0 && index < builtInIRs.size())
        plugin.selectBuiltIn(builtInIRs[index].id);

    refresh();
}

void ConvolutionReverbPanel::setBypassed(bool shouldBeBypassed)
{
    auto& parameter = plugin.params.bypass;
    auto* host = plugin.hostEditListener();

    if (host != nullptr)
        host->beginParameterEdit(parameter.index());

    parameter.setOn(shouldBeBypassed);

    if (host != nullptr)
    {
        host->performParameterEdit(parameter.index(), parameter.getNormalized());
        host->endParameterEdit(parameter.index());
    }
}

void ConvolutionReverbPanel::refreshResponses()
{
    const auto& selection = plugin.getSelection();

    if (shownSelection == selection)
        return;

    shownSelection = selection;
    responses.clear();

    for (const auto& response: ConvolutionReverb::getBuiltInIRs())
        responses.addItem(response.getLabel());

    if (selection.isFile())
    {
        responses.addItem(plugin.getSelectionName());
        responses.setSelectedIndex(responses.getNumItems() - 1);
    }
    else
    {
        responses.setSelectedIndex(
            ConvolutionReverb::findBuiltInIR(selection.builtIn));
    }
}

std::string ConvolutionReverbPanel::describeStatus() const
{
    if (!plugin.getLoadError().empty())
        return plugin.getLoadError();

    if (plugin.getPlayer().isBuilding())
        return "Loading...";

    auto info = plugin.getPlayer().getInfo();
    return info ? plugin.getSelectionName() + ", " + describeResponse(*info)
                : std::string {};
}

} // namespace MakeASoundExamples
