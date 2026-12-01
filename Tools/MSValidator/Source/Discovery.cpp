#include "Discovery.h"
#include "External.h"

#include <MakeASound/Hosting/Scan/ScanCoordinator.h>
#include <MakeASound/Validator/Locale.h>

#include <ScanProtocol/ScanWorker.h>

#include <algorithm>
#include <filesystem>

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
    auto scanner = TargetScanner(formats);
    scanner.start(targets, inProcess, jobs, timeoutMs);

    while (scanner.isRunning())
    {
        scanner.poll();

        // Until a worker ends or comes due; the bound only caps a missed wake.
        if (scanner.isRunning())
            scanner.waitForActivity(1000);
    }

    return scanner.result();
}

namespace
{
bool isFailure(const Hosting::ModuleScan& scan) noexcept
{
    return !scan.error.empty() || scan.crashed || scan.classes.empty();
}
} // namespace

struct TargetScanner::Impl
{
    Impl(TargetScanner& ownerToUse, const Hosting::FormatManager& formatsToUse)
        : owner(ownerToUse)
        , formats(formatsToUse)
        , coordinator(formatsToUse)
        , command(ScanProtocol::defaultWorkerCommand())
    {
        coordinator.onModuleScanned = [this](const Hosting::ModuleScan& scan)
        { land(scan); };
    }

    ~Impl() { coordinator.cancel(); }

    void start(const Vector<std::string>& targetsToScan,
               bool inProcessToUse,
               int jobs,
               int timeoutMs)
    {
        coordinator.cancel();

        targets = targetsToScan;
        inProcess = inProcessToUse;
        nextTarget = 0;
        scans.clear();
        discovered = {};
        running = true;

        if (!inProcess && !targets.empty())
        {
            coordinator.setWorkerCommand(command);
            coordinator.setMaxConcurrent(jobs);
            coordinator.setTimeoutMs(timeoutMs);
            coordinator.start(targets);
        }
    }

    void poll()
    {
        if (!running)
            return;

        if (inProcess)
        {
            if (nextTarget < targets.size())
            {
                // On this thread, the message thread, rather than
                // ScanCoordinator's in-process threads: a plugin must be loaded
                // and destroyed here. Each scan sets back whatever C locale its
                // plugin switched to, so it reaches neither the next plugin's
                // tests nor this tool's own output.
                const auto& target = targets[nextTarget++];
                auto scan = Hosting::ModuleScan();

                {
                    const auto locale = Validator::ScopedLocaleRestore();
                    scan = formats.scanTarget(target).scan;
                }

                land(scan);
                return;
            }
        }
        else
        {
            coordinator.poll();

            if (coordinator.isRunning())
                return;
        }

        running = false;

        if (owner.onFinished)
            owner.onFinished();
    }

    void waitForActivity(int capMs)
    {
        if (running && !inProcess)
            coordinator.waitForActivity(capMs);
    }

    void cancel()
    {
        nextTarget = targets.size();
        coordinator.cancel();
    }

    void land(const Hosting::ModuleScan& scan)
    {
        scans.add(scan);
        rebuild();

        if (isFailure(scan))
        {
            if (owner.onScanFailed)
                owner.onScanFailed(scan);

            return;
        }

        if (owner.onPluginFound)
            for (const auto& plugin: scan.classes)
                owner.onPluginFound(plugin);
    }

    // In the order the targets were given, whatever order the scans ended in.
    void rebuild()
    {
        discovered = {};

        for (const auto& target: targets)
        {
            for (const auto& scan: scans)
            {
                if (scan.path != target)
                    continue;

                if (isFailure(scan))
                    discovered.failures.add(scan);
                else
                    for (const auto& plugin: scan.classes)
                        discovered.plugins.add(plugin);
            }
        }
    }

    TargetScanner& owner;
    const Hosting::FormatManager& formats;
    Hosting::ScanCoordinator coordinator;
    Hosting::WorkerCommand command;

    Vector<std::string> targets;
    bool inProcess = false;
    int nextTarget = 0;
    bool running = false;

    Vector<Hosting::ModuleScan> scans;
    Discovered discovered;
};

TargetScanner::TargetScanner(const Hosting::FormatManager& formats)
    : impl(EA::makeOwned<Impl>(*this, formats))
{
}

TargetScanner::~TargetScanner() = default;

void TargetScanner::setWorkerCommand(Hosting::WorkerCommand command)
{
    impl->command = std::move(command);
}

void TargetScanner::start(const Vector<std::string>& targets,
                          bool inProcess,
                          int jobs,
                          int timeoutMs)
{
    impl->start(targets, inProcess, jobs, timeoutMs);
}

void TargetScanner::poll()
{
    impl->poll();
}

void TargetScanner::waitForActivity(int capMs)
{
    impl->waitForActivity(capMs);
}

void TargetScanner::cancel()
{
    impl->cancel();
}

bool TargetScanner::isRunning() const
{
    return impl->running;
}

int TargetScanner::completed() const
{
    return impl->scans.size();
}

int TargetScanner::total() const
{
    return impl->targets.size();
}

const Discovered& TargetScanner::result() const
{
    return impl->discovered;
}

} // namespace MakeASound::MSValidator
