#include "External.h"

#include <eacp/Core/Utils/Strings.h>

#include <filesystem>

namespace MakeASound::MSValidator
{

namespace
{
Vector<std::string> linesOf(std::string_view text)
{
    auto lines = Vector<std::string>();

    eacp::Strings::forEachLine(text,
                               [&](std::string_view line)
                               {
                                   if (!line.empty())
                                       lines.add(std::string(line));
                               });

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
