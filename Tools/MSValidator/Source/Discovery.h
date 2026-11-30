#pragma once

#include <MakeASound/Hosting/FormatManager.h>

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
// that crashes on load is a failure here, not the end of the run.
Discovered scanTargets(const Hosting::FormatManager& formats,
                       const Vector<std::string>& targets,
                       bool inProcess,
                       int jobs,
                       int timeoutMs);

} // namespace MakeASound::MSValidator
