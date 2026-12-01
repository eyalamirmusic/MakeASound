#include "PluginPicker.h"

#include <utility>

namespace MakeASound::MSValidator::UI
{

void choosePluginAsync(eacp::Apps::FileChosenCallback onChosen)
{
    auto options = eacp::Apps::FilePickerOptions();
    options.title = "Open a plugin to validate";
    options.allowedExtensions = {"vst3", "clap", "component"};

    eacp::Apps::chooseFileAsync(options, std::move(onChosen));
}

} // namespace MakeASound::MSValidator::UI
