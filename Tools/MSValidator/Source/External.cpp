#include "External.h"

#include <MakeASound/Hosting/Scan/ExecutablePath.h>

#include <filesystem>

namespace MakeASound::MSValidator
{

namespace
{
Vector<std::string> linesOf(std::string_view text)
{
    auto lines = Vector<std::string>();
    auto start = std::size_t(0);

    while (start < text.size())
    {
        auto end = text.find('\n', start);

        if (end == std::string_view::npos)
            end = text.size();

        auto line = std::string(text.substr(start, end - start));

        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        if (!line.empty())
            lines.add(std::move(line));

        start = end + 1;
    }

    return lines;
}

// An external validator run directly as a process, as the test `test`: its
// output as the messages, an error when it never ran to an answer, otherwise
// passed when `succeeded` and failed with `failure`.
Validator::TestResult judgeProcess(std::string_view test,
                                   std::string_view program,
                                   const Hosting::WorkerResult& result,
                                   std::int64_t seed,
                                   int timeoutMs,
                                   bool succeeded,
                                   const std::string& failure)
{
    const auto name = std::string(test);

    auto judged = Validator::TestResult();
    judged.test = name;
    judged.seed = seed;
    judged.durationMs = result.durationMs;
    judged.messages = linesOf(result.output);

    for (const auto& line: linesOf(result.errorOutput))
        judged.messages.add(line);

    switch (result.end)
    {
        case Hosting::WorkerEnd::notLaunched:
            judged.status = Validator::Status::error;
            judged.messages.add("ERROR: " + std::string(program)
                                + " could not be launched");
            break;

        case Hosting::WorkerEnd::timedOut:
            judged.status = Validator::Status::error;
            judged.messages.add("ERROR: " + name + " was killed after "
                                + std::to_string(timeoutMs) + " ms");
            break;

        case Hosting::WorkerEnd::crashed:
            judged.status = Validator::Status::error;
            judged.messages.add(
                result.signal != 0
                    ? "ERROR: " + name + " crashed (signal "
                          + std::to_string(result.signal) + ")"
                    : "ERROR: " + name + " crashed (exit code "
                          + std::to_string(result.exitCode) + ")");
            break;

        case Hosting::WorkerEnd::exited:
            if (succeeded)
            {
                judged.status = Validator::Status::passed;
                judged.passes = 1;
            }
            else
            {
                judged.status = Validator::Status::failed;
                judged.failures = 1;
                judged.messages.add(failure);
            }
            break;
    }

    return judged;
}
} // namespace

Validator::TestResult
    judgeAuval(const Hosting::WorkerResult& result, std::int64_t seed, int timeoutMs)
{
    const auto succeeded =
        result.exitCode == 0
        && result.output.find("AU VALIDATION SUCCEEDED") != std::string::npos;

    return judgeProcess(auvalTestName,
                        "/usr/bin/auval",
                        result,
                        seed,
                        timeoutMs,
                        succeeded,
                        "FAILED: auval exited with code "
                            + std::to_string(result.exitCode)
                            + " without AU VALIDATION SUCCEEDED");
}

std::optional<std::string> vst3ValidatorExecutable()
{
    const auto name = std::string_view(MSVALIDATOR_VST3_VALIDATOR_NAME);

    if (name.empty())
        return std::nullopt;

    const auto path =
        std::filesystem::path(Hosting::currentExecutablePath()).parent_path() / name;
    auto error = std::error_code();

    if (!std::filesystem::is_regular_file(path, error))
        return std::nullopt;

    return path.string();
}

std::optional<Hosting::WorkerJob>
    vst3ValidatorJob(const Hosting::PluginDescription& plugin,
                     const std::string& executable,
                     int strictness,
                     bool verbose,
                     int timeoutMs)
{
    if (plugin.format != PluginFormat::VST3 || executable.empty())
        return std::nullopt;

    auto job = Hosting::WorkerJob();
    job.executable = executable;

    if (strictness > vst3ValidatorLevel)
        job.arguments.add("-e");

    if (!verbose)
        job.arguments.add("-q");

    job.arguments.add(plugin.path);
    job.timeoutMs = timeoutMs;
    job.mergeErrorOutput = true;
    return job;
}

Validator::TestResult judgeVST3Validator(const Hosting::WorkerResult& result,
                                         std::int64_t seed,
                                         int timeoutMs)
{
    const auto code = std::to_string(result.exitCode);
    auto judged = judgeProcess(vst3ValidatorTestName,
                               "the VST 3 validator",
                               result,
                               seed,
                               timeoutMs,
                               result.exitCode == 0,
                               "FAILED: vst3 validator exited with code " + code);

    if (result.end == Hosting::WorkerEnd::exited && result.exitCode == 0)
        judged.messages.add("vst3 validator exited with code: " + code);

    return judged;
}

bool isAAXBundle(std::string_view path)
{
    auto bundle = std::filesystem::path(path);

    if (!bundle.has_filename())
        bundle = bundle.parent_path();

    return bundle.extension() == ".aaxplugin";
}

Hosting::PluginDescription describeAAXBundle(const std::string& bundle)
{
    auto path = std::filesystem::path(bundle);

    if (!path.has_filename())
        path = path.parent_path();

    auto description = Hosting::PluginDescription();
    description.format = PluginFormat::AAX;
    description.path = bundle;
    description.classId = bundle;
    description.name = path.stem().string();
    return description;
}

} // namespace MakeASound::MSValidator
