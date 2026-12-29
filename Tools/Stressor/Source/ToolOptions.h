#pragma once

#include "External.h"

#include <MakeASound/Validator/Options.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace MakeASound::Stressor
{

// Stressor's strictness when none is given (the command line, list-tests and
// the window): 10, every test at its most thorough, not the 5 that stays
// Validator::Options' own default.
inline constexpr auto defaultStrictness = 10;

// Validator::Options as Stressor defaults them: defaultStrictness, and the
// library's defaults for the rest.
Validator::Options defaultValidationOptions();

// Where each job runs.
enum class RunMode
{
    // A worker process per test: a crash or a hang costs one test, and every
    // test gets a fresh process. The default.
    perTest,

    // A worker process per plugin, running its tests in turn (a fresh instance
    // each): the module loads once. A crash costs the test it happened in, and
    // the plugin's remaining tests go on in a new worker.
    perPlugin,

    // Everything in this process, one test after another: for a debugger. A
    // crash ends the run.
    inProcess
};

std::string_view toString(RunMode mode) noexcept;
std::optional<RunMode> runModeNamed(std::string_view name);

// Everything a validate command line says.
struct ToolOptions
{
    // The validator's options, at defaultStrictness unless given; the seed
    // resolved by the caller.
    Validator::Options validation = defaultValidationOptions();

    // Bundles, folders and Audio Unit identifiers.
    Vector<std::string> paths;

    RunMode mode = RunMode::perTest;

    // Workers at once.
    int jobs = 1;

    // Workers of one plugin at once; 0 for no limit beyond `jobs`.
    int maxPerPlugin = 0;

    // A plugin's first failure skips the rest of its tests.
    bool failFast = false;

    ExternalSelection externals;

    // The only tests to run, by name (validTestNames()); empty runs every test.
    // A test named here still runs only where its level, the plugin and the
    // disabled tests allow it, and an external validator only where it is
    // selected (naming the vst3 validator here selects it, unless --external
    // or --no-external said otherwise: it is off by default).
    Vector<std::string> tests;

    // Where each plugin's text log and JSON report go; empty for none.
    std::string outputDir;

    // A JUnit XML report of the whole run; empty for none.
    std::string junitXml;

    // The JSON report: one plugin's object, or an array of them.
    std::string jsonResults;

    // The command line, for the reports and a repro line.
    std::string command;
};

// A seed as hex ("0x7b2f") or as a decimal number.
std::optional<std::int64_t> parseSeed(std::string_view text);

// "44100,48000" and the like; nullopt when any item does not parse or none is
// there.
std::optional<Vector<double>> parseNumberList(std::string_view text);
std::optional<Vector<int>> parseWholeNumberList(std::string_view text);

// --disabled-tests names a file of test names, one per line; a
// comma-separated list of names is accepted too. Blank lines and lines starting
// with '#' are ignored.
Vector<std::string> parseDisabledTests(std::string_view text);

// "auval,vst3validator" ("vst3 validator" too), "none" or "" (none).
std::optional<ExternalSelection> parseExternals(std::string_view text);

// Every item of a comma-separated list, trimmed, empty ones dropped.
Vector<std::string> splitList(std::string_view text, char separator = ',');

// What --tests may name: every core test, then auval and the vst3 validator,
// in that order.
Vector<std::string> validTestNames();

// Spells each of `names` as validTestNames() does (a name matches in any case),
// and answers the problem when one names no test, listing the valid names;
// empty when every name is a test.
std::string resolveTestNames(Vector<std::string>& names);

// Whether `options` let the test named `name` run: --tests names it, or names
// nothing.
bool isSelected(const ToolOptions& options, std::string_view name);

// "VST3", "AU", "CLAP" and the like.
std::string_view formatLabel(PluginFormat format) noexcept;

// A seed as hex: "0x2026".
std::string seedText(std::int64_t seed);

} // namespace MakeASound::Stressor
