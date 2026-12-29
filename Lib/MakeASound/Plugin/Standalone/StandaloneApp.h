#pragma once

#include "SettingsPanel.h"
#include "StandaloneHost.h"
#include "../Core/Editor.h"

namespace MakeASound::Standalone
{

// The default standalone app: a StandaloneHost with the module's first plugin and
// its editor, the settings panel picking its devices. What shows them is the
// Shell: on the desktop (StandaloneApp-Desktop.cpp) the editor window, the
// settings window, the menu bar and the typing keyboard; on iOS and Android
// (StandaloneApp-Mobile.cpp) one screen, the editor under a bar whose button
// swaps it for the settings panel and its resets. One page shows at a time, the
// bar drawn inside its tree, since an Android window has one presenting surface.
// The web (StandaloneApp-Web.cpp) has the mobile screen in its one canvas, with
// the typing keyboard toggled from the bar.
// The settings are made when opened, from the host's current state, and
// destroyed when closed. The host is the first member, so it goes last: the
// shell, its windows and the editor first, then the host's stream, then its
// wrapper, all on the main thread.
class StandaloneApp
{
public:
    StandaloneApp();
    ~StandaloneApp();

    StandaloneApp(const StandaloneApp&) = delete;
    StandaloneApp& operator=(const StandaloneApp&) = delete;

private:
    struct Shell;

    // What every shell does the same way, in StandaloneApp.cpp. The settings
    // exist only while shown, so a panel argument is null while they are closed.
    static OwningPointer<Editor> createEditor(StandaloneHost& host);
    static OwningPointer<SettingsPanel> createSettings(StandaloneHost& host,
                                                       SettingsPanelOptions options);
    static void resetAudioAndMidi(SettingsPanel* panel, StandaloneHost& host);

    // The shell's timer: host.poll(), the panel shown what it reopened.
    static void pollHost(SettingsPanel* panel, StandaloneHost& host);
    static constexpr auto pollHz = 1;

    StandaloneHost host;
    OwningPointer<Shell> shell;
};

} // namespace MakeASound::Standalone
