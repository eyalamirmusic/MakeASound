#pragma once

#include "ToolOptions.h"

#include <MakeASound/Hosting/PluginDescription.h>

#include <eacp/Core/App/Args.h>

#include <optional>
#include <string>
#include <string_view>

namespace MakeASound::MSValidator
{

// The --help text in Resources/ named `name` ("Description.txt",
// "Epilogue.txt"), its final newline trimmed.
std::string helpText(const std::string& name);

// What a validate command line binds to before it is checked and converted into
// `tool` (finishOptions).
struct CommandLineInput
{
    ToolOptions tool;
    std::string seed;
    std::string sampleRates;
    std::string blockSizes;
    std::string disabledTests;
    std::string tests;
    std::string runMode = "per-test";
    std::string externals;
    bool noExternal = false;
    Vector<std::string> validatePaths;
};

// Declares the validate options on `cli`, bound into `line`. Set
// line.tool.jobs to its default first: the help text shows it.
void declareOptions(eacp::Args::Parser& cli, CommandLineInput& line);

// Converts the text options into line.tool; an error message, or empty.
std::string finishOptions(CommandLineInput& line);

// What parseToolOptions made of a command line: the options, or why there are
// none (the parser's error, "help" for --help, or finishOptions' problem).
struct ParsedOptions
{
    std::optional<ToolOptions> options;
    std::string problem;
};

// A validate command line (without the program and without "validate"), parsed
// as the tool parses it, printing nothing. The seed is left as given (0 when
// none), and `command` empty.
ParsedOptions parseToolOptions(const Vector<std::string>& arguments);

// `options` as validate arguments, without the program: each option only when
// it differs from the tool's default (the seed when it is not 0, --jobs when it
// is not Hosting::defaultWorkerJobCount()), the plugins last. Parsing them
// gives `options` back, `command` aside.
Vector<std::string> argumentsFor(const ToolOptions& options);

// One argument quoted for this platform's shell (POSIX sh; on Windows the
// rules CommandLineToArgvW reads), unchanged when it needs no quoting.
std::string quoteArgument(std::string_view argument);

// "MSValidator" and argumentsFor(options), each quoted, as one line to paste
// into a shell.
std::string commandLineFor(const ToolOptions& options);

// The options that repeat one test of one plugin from a run under `run`: the
// plugin's path (its scan target, which says its format: a bundle, or an Audio
// Unit's identifier), the strictness, the seed, --tests with only `test`, the
// sample rates and block sizes, and the run mode and timeout when they are not
// the defaults. Nothing else: no reports, no externals but the one named.
ToolOptions reproOptionsFor(const ToolOptions& run,
                            const Hosting::PluginDescription& plugin,
                            std::string_view test);

// commandLineFor(reproOptionsFor(run, plugin, test)).
std::string reproCommandFor(const ToolOptions& run,
                            const Hosting::PluginDescription& plugin,
                            std::string_view test);

} // namespace MakeASound::MSValidator
