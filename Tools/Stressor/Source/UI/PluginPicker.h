#pragma once

#include <eacp/Core/App/FilePicker.h>

// The "Open plugin…" picker, per platform. A plugin is a bundle (a folder) on
// macOS, which eacp's file chooser would open into rather than pick, so the
// macOS picker (PluginPicker-macOS.mm) takes files and folders, bundles as
// they are. Elsewhere (PluginPicker-Default.cpp) eacp's chooser filtered by
// the plugin extensions.
namespace MakeASound::Stressor::UI
{

// Shows the picker and returns at once; `onChosen` is called later on the UI
// thread with the path, or nullopt when cancelled.
void choosePluginAsync(eacp::Apps::FileChosenCallback onChosen);

} // namespace MakeASound::Stressor::UI
