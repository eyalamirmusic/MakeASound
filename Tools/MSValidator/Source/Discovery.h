#pragma once

#include <MakeASound/Hosting/FormatManager.h>
#include <MakeASound/Hosting/Scan/WorkerCommand.h>

#include <functional>
#include <string>

namespace MakeASound::MSValidator
{

// The scan targets the paths on a command line name, sorted by what can
// validate them.
struct Targets
{
    // What a host format claims: a module bundle, an Audio Unit identifier, or
    // everything those formats find in a folder.
    Vector<std::string> hostable;

    // .aaxplugin bundles, which only aaxval validates.
    Vector<std::string> aaxBundles;

    // What nothing claims, nor exists.
    Vector<std::string> unknown;
};

// Each path a bundle (or bare module), an Audio Unit identifier
// ("aufx:dely:appl"), or a folder of either, expanded through `formats`
// (findTargets; the registry formats are asked about identifiers only, never
// about a folder). Deduplicated, in the order given.
Targets expandTargets(const Hosting::FormatManager& formats,
                      const Vector<std::string>& paths);

// How many scan workers run at once where the tool picks: this machine's
// hardware concurrency (std::thread::hardware_concurrency(), through eacp), at
// least 1. Unlike Hosting::defaultScanJobCount() it is not capped at 8: a scan
// worker loads one plugin, describes it and exits, so a sweep is bound by its
// plugins' load times, and every core shortens it.
int scanJobCount();

// What scanning the hostable targets came to.
struct Discovered
{
    // Every class every target exposes.
    Vector<Hosting::PluginDescription> plugins;

    // The scans that failed or crashed, each a target that cannot be validated.
    Vector<Hosting::ModuleScan> failures;
};

// Scans `targets`, out of process through this binary's scan worker
// (--makeasound-scan, Apps/ScanProtocol) unless `inProcess`, `jobs` at a time,
// each worker killed past `timeoutMs`. Scanning runs plugin code, so a plugin
// that crashes on load is a failure here, not the end of the run. A
// TargetScanner run to the end.
Discovered scanTargets(const Hosting::FormatManager& formats,
                       const Vector<std::string>& targets,
                       bool inProcess,
                       int jobs,
                       int timeoutMs);

// scanTargets as a pollable message-thread object, for a loop or a GUI's
// timer: start() queues the targets, poll() moves the scan on, and every
// callback fires from poll(). Out of process it runs over a ScanCoordinator
// whose worker is this binary (ScanProtocol::defaultWorkerCommand(), unless
// setWorkerCommand gives another); in process it scans one target per poll(),
// on this thread, since a plugin must be loaded and destroyed on the message
// thread.
class TargetScanner
{
public:
    explicit TargetScanner(const Hosting::FormatManager& formats);
    ~TargetScanner();

    TargetScanner(const TargetScanner&) = delete;
    TargetScanner& operator=(const TargetScanner&) = delete;

    // The scan worker; taking effect on the next start().
    void setWorkerCommand(Hosting::WorkerCommand command);

    // Starts a scan of `targets` (a scan under way is dropped first). Fires
    // nothing itself: an empty list finishes on the next poll().
    void start(const Vector<std::string>& targets,
               bool inProcess,
               int jobs,
               int timeoutMs);

    void poll();

    // Sleeps until poll() has something to do, at most `capMs`; at once when
    // scanning in process or not running.
    void waitForActivity(int capMs);

    // Stops the scan: workers are killed and the targets not yet scanned are
    // dropped. What was found stands, and the scan finishes on the next poll().
    void cancel();

    // From start() until the poll() that fires onFinished.
    bool isRunning() const;

    // Targets scanned so far, and in all.
    int completed() const;
    int total() const;

    // What the targets came to, in the order given: complete once the scan has
    // finished, and what has been found so far before.
    const Discovered& result() const;

    // A class of a target scanned, as each scan lands.
    std::function<void(const Hosting::PluginDescription&)> onPluginFound;

    // A scan that failed, crashed or found no plugin.
    std::function<void(const Hosting::ModuleScan&)> onScanFailed;

    // After the last target's callbacks.
    std::function<void()> onFinished;

private:
    struct Impl;
    OwningPointer<Impl> impl;
};

} // namespace MakeASound::MSValidator
