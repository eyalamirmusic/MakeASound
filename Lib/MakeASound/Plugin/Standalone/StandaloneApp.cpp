#include "StandaloneApp.h"
#include "EditorWindow.h"

namespace MakeASound::Standalone
{

// GenericEditor even for a plugin whose hasEditor() is false: the app has to
// show a window, and there is no host page to show instead.
OwningPointer<Editor> StandaloneApp::createEditor(StandaloneHost& host)
{
    return createWindowEditor(host.plugin());
}

// The panel's callbacks hold it and the host, both outliving them: the panel
// owns them, and the host outlives the shell that owns the panel.
OwningPointer<SettingsPanel>
    StandaloneApp::createSettings(StandaloneHost& host, SettingsPanelOptions options)
{
    auto panel = EA::makeOwned<SettingsPanel>(
        host.devices(), host.midi(), std::move(options));
    auto& shown = *panel;

    shown.onConfigChanged = [&shown, &host](const StreamConfig& config)
    {
        host.applyConfig(config);
        shown.setConfig(host.config());
    };

    shown.onMidiInputToggled = [&host](int id, bool open)
    { host.setMidiInputOpen(id, open); };

    shown.onMidiOutputChanged = [&shown, &host](std::optional<int> id)
    {
        host.setMidiOutput(id);
        shown.setMidiOutput(host.midiOutput());
    };

    shown.onTestOutput = [&host] { host.playTestTone(); };

    shown.setConfig(host.config());
    shown.setMidiOutput(host.midiOutput());

    return panel;
}

void StandaloneApp::resetAudioAndMidi(SettingsPanel* panel, StandaloneHost& host)
{
    host.resetAudioAndMidi();

    if (panel == nullptr)
        return;

    panel->setConfig(host.config());
    panel->setMidiOutput(std::nullopt);
    panel->refresh();
}

void StandaloneApp::pollHost(SettingsPanel* panel, StandaloneHost& host)
{
    if (!host.poll() || panel == nullptr)
        return;

    panel->setMidiOutput(host.midiOutput());
    panel->refresh();
}

} // namespace MakeASound::Standalone
