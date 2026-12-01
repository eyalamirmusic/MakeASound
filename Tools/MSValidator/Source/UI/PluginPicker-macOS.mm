#include "PluginPicker.h"

#import <AppKit/AppKit.h>

#include <optional>
#include <string>
#include <utility>

namespace MakeASound::MSValidator::UI
{

// Files and folders both: a .vst3, .component or .clap bundle is a folder,
// and one that macOS does not know as a package would only be opened into by
// a files-only panel. A plain folder picked is scanned as one, which is what
// the window does with it anyway.
void choosePluginAsync(eacp::Apps::FileChosenCallback onChosen)
{
    auto* panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = YES;
    panel.treatsFilePackagesAsDirectories = NO;
    panel.allowsMultipleSelection = NO;
    panel.resolvesAliases = YES;
    panel.message = @"Open a plugin (.vst3, .component or .clap) to validate";

    auto callback = std::move(onChosen);

    [panel beginWithCompletionHandler:^(NSModalResponse response) {
      auto path = std::optional<std::string>();

      if (response == NSModalResponseOK && panel.URLs.firstObject != nil)
          path = std::string(panel.URLs.firstObject.fileSystemRepresentation);

      callback(path);
    }];
}

} // namespace MakeASound::MSValidator::UI
