#pragma once

#include "../Common/Common.h"

#include <Miro/Reflection/ReflectMacro.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace MakeASound::Validator
{

// How strictly, and over what, a run validates. The fields are pluginval's
// options under the same meanings, so a pluginval command line carries over: a
// strictness of 1 to 10 (5 by default, 10 in most CIs) picks which tests run, and
// `disabledTests` names them as pluginval does.
//
// Reflected, so a worker process is handed the run's options as they are.
struct Options
{
    MIRO_REFLECT(strictness,
                 sampleRates,
                 blockSizes,
                 seed,
                 repeats,
                 randomise,
                 skipGuiTests,
                 disabledTests,
                 timeoutMs,
                 verbose)

    // 1 to 10. A test runs when its level is at most this.
    int strictness = 5;

    // What "Audio processing" prepares for, every rate with every block size.
    Vector<double> sampleRates {44100.0, 48000.0, 96000.0};
    Vector<int> blockSizes {64, 128, 256, 512, 1024};

    // The run's seed, which every test's own random sequence derives from
    // (seedFor), so one seed reproduces a whole run. 0 picks one: resolve it once
    // per run with resolveSeed() and report what it picked.
    std::int64_t seed = 0;

    // How many times each test runs, each repeat with a sequence of its own.
    int repeats = 1;

    // Runs the jobs in an order shuffled by the seed rather than the catalogue's.
    bool randomise = false;

    // Leaves out every test that opens an editor.
    bool skipGuiTests = false;

    // Tests not to run, by name.
    Vector<std::string> disabledTests;

    // How long one test may take. In this process it is a deadline the tests'
    // loops honour (TestContext::expired); a worker's parent kills past it.
    int timeoutMs = 30000;

    // Whether TestContext::logVerbose writes.
    bool verbose = false;
};

// `seed` when it is not 0, else a fresh one from the system's entropy, never 0.
std::int64_t resolveSeed(std::int64_t seed);

// Whether `options` disable the test named `name`.
bool isDisabled(const Options& options, std::string_view name);

} // namespace MakeASound::Validator
