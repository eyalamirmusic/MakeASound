#include "Discovery.h"
#include "External.h"

#include <MakeASound/Hosting/Scan/ScanCoordinator.h>
#include <MakeASound/Validator/Locale.h>

#include <ScanProtocol/ScanWorker.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

namespace MakeASound::MSValidator
{

namespace
{
namespace fs = std::filesystem;

void addOnce(Vector<std::string>& list, const std::string& item)
{
    if (std::find(list.begin(), list.end(), item) == list.end())
        list.add(item);
}

// A folder to look into, as opposed to a bundle, which is a folder too on
// macOS.
bool isPlainFolder(const std::string& path)
{
    auto folder = fs::path(path);
    auto error = std::error_code();

    if (!fs::is_directory(folder, error))
        return false;

    if (!folder.has_filename())
        folder = folder.parent_path();

    const auto extension = folder.extension();

    return extension != ".vst3" && extension != ".component" && extension != ".clap"
           && extension != ".aaxplugin";
}

// The .aaxplugin bundles directly inside `folder`, sorted.
Vector<std::string> aaxBundlesIn(const std::string& folder)
{
    auto bundles = Vector<std::string>();
    auto error = std::error_code();

    for (const auto& entry: fs::directory_iterator(folder, error))
        if (isAAXBundle(entry.path().string()))
            bundles.add(entry.path().string());

    std::sort(bundles.begin(), bundles.end());
    return bundles;
}

// Every target the file-based formats find under `folder`. An Audio Unit lives
// in a registry, and asked about a folder its format answers every one
// installed.
Vector<std::string> targetsIn(const Hosting::FormatManager& formats,
                              const std::string& folder)
{
    auto targets = Vector<std::string>();

    for (auto i = 0; i < formats.size(); ++i)
    {
        const auto& format = formats[i];

        if (format.format() == PluginFormat::AU)
            continue;

        for (const auto& target: format.findTargets({folder}))
            addOnce(targets, target);
    }

    return targets;
}
} // namespace

Targets expandTargets(const Hosting::FormatManager& formats,
                      const Vector<std::string>& paths)
{
    auto targets = Targets();

    for (const auto& path: paths)
    {
        if (isPlainFolder(path))
        {
            for (const auto& target: targetsIn(formats, path))
                addOnce(targets.hostable, target);

            for (const auto& bundle: aaxBundlesIn(path))
                addOnce(targets.aaxBundles, bundle);

            continue;
        }

        if (isAAXBundle(path))
        {
            addOnce(targets.aaxBundles, path);
            continue;
        }

        const auto* format = formats.findForTarget(path);

        if (format == nullptr || !format->targetExists(path))
        {
            addOnce(targets.unknown, path);
            continue;
        }

        addOnce(targets.hostable, path);
    }

    return targets;
}

Discovered scanTargets(const Hosting::FormatManager& formats,
                       const Vector<std::string>& targets,
                       bool inProcess,
                       int jobs,
                       int timeoutMs)
{
    auto discovered = Discovered();
    auto scans = Vector<Hosting::ModuleScan>();

    if (inProcess)
    {
        // On this thread, the message thread, rather than ScanCoordinator's
        // in-process threads: a plugin must be loaded and destroyed here. Each
        // scan sets back whatever C locale its plugin switched to, so it reaches
        // neither the next plugin's tests nor this tool's own output.
        for (const auto& target: targets)
        {
            const auto locale = Validator::ScopedLocaleRestore();
            scans.add(formats.scanTarget(target).scan);
        }
    }
    else if (!targets.empty())
    {
        auto coordinator = Hosting::ScanCoordinator(formats);
        coordinator.setWorkerCommand(ScanProtocol::defaultWorkerCommand());
        coordinator.setMaxConcurrent(jobs);
        coordinator.setTimeoutMs(timeoutMs);

        coordinator.onModuleScanned = [&scans](const Hosting::ModuleScan& scan)
        { scans.add(scan); };

        coordinator.start(targets);

        while (coordinator.isRunning())
        {
            coordinator.poll();

            // Until a worker ends or comes due; the bound only caps a missed wake.
            coordinator.waitForActivity(1000);
        }
    }

    // In the order the targets were given, whatever order the scans ended in.

    for (const auto& target: targets)
    {
        for (const auto& scan: scans)
        {
            if (scan.path != target)
                continue;

            if (!scan.error.empty() || scan.crashed || scan.classes.empty())
                discovered.failures.add(scan);
            else
                for (const auto& plugin: scan.classes)
                    discovered.plugins.add(plugin);
        }
    }

    return discovered;
}

} // namespace MakeASound::MSValidator
