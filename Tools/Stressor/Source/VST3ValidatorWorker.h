#pragma once

#include <optional>

namespace MakeASound::Stressor
{

// With `--makeasound-vst3validator <args>` first on the command line
// setCommandLineArgs stored, runs Steinberg's validator over `<args>`, as its
// own executable would, and returns its exit code; nullopt for any other command
// line. Prints nothing of its own before the validator runs. In a build without
// the validator (VST3ValidatorWorker-Off.cpp) it says so and returns 2. Called
// from main(), before anything else, in the worker process the "vst3 validator"
// job launches.
std::optional<int> runVST3ValidatorIfRequested();

} // namespace MakeASound::Stressor
