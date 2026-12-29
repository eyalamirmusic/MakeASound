// Compiled once, as MakeASoundCLAPEntry, and linked into each <Name>-CLAP module
// as objects: the plugin's own TU defines describeModule(), and the module's
// ModuleId.cpp the bundle id the plugin ids derive from.
#include "Factory.h"
#include "Gui.h"
#include "Presets.h"
#include "../Realtime/MessageThread.h"

#include <clap/entry.h>

#include <cstring>

namespace
{
// init and deinit may come more than once each, so only the last deinit
// releases anything. Never two at once, by the entry's contract.
int initCount = 0;

bool entryInit(const char*) noexcept
{
    ++initCount;
    return true;
}

// The host unloads the module after the last one: the views' drawing devices,
// then the message thread's window, scheduler and queue go while our code is
// still mapped, as VST3's ModuleTerminator does (see VST3/EntryPoint.cpp).
void entryDeinit() noexcept
{
    if (initCount <= 0 || --initCount > 0)
        return;

    try
    {
        MakeASound::CLAP::releaseViewDevices();
    }
    catch (...)
    {
    }

    MakeASound::releaseHostMessageThread();
}

const MakeASound::ModuleDescription& thisModule()
{
    static const auto module = MakeASound::describeModule();
    return module;
}

bool is(const char* id, const char* wanted) noexcept
{
    return std::strcmp(id, wanted) == 0;
}

// The plugins, and the programs as presets (Presets.h).
const void* entryFactory(const char* id) noexcept
{
    if (id == nullptr)
        return nullptr;

    try
    {
        if (is(id, CLAP_PLUGIN_FACTORY_ID))
        {
            static const auto factory = MakeASound::CLAP::Factory(
                thisModule(), MakeASound::CLAP::moduleBundleId());
            return factory.get();
        }

        if (is(id, CLAP_PRESET_DISCOVERY_FACTORY_ID)
            || is(id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT))
        {
            static const auto discovery = MakeASound::CLAP::PresetDiscovery(
                thisModule(), MakeASound::CLAP::moduleBundleId());
            return discovery.get();
        }
    }
    catch (...)
    {
    }

    return nullptr;
}
} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION_INIT, entryInit, entryDeinit, entryFactory};
