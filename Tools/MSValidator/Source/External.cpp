#include "External.h"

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
} // namespace

Validator::TestResult
    judgeAuval(const Hosting::WorkerResult& result, std::int64_t seed, int timeoutMs)
{
    auto judged = Validator::TestResult();
    judged.test = std::string(auvalTestName);
    judged.seed = seed;
    judged.durationMs = result.durationMs;
    judged.messages = linesOf(result.output);

    for (const auto& line: linesOf(result.errorOutput))
        judged.messages.add(line);

    const auto succeeded =
        result.output.find("AU VALIDATION SUCCEEDED") != std::string::npos;

    switch (result.end)
    {
        case Hosting::WorkerEnd::notLaunched:
            judged.status = Validator::Status::error;
            judged.messages.add("ERROR: /usr/bin/auval could not be launched");
            break;

        case Hosting::WorkerEnd::timedOut:
            judged.status = Validator::Status::error;
            judged.messages.add("ERROR: auval was killed after "
                                + std::to_string(timeoutMs) + " ms");
            break;

        case Hosting::WorkerEnd::crashed:
            judged.status = Validator::Status::error;
            judged.messages.add("ERROR: auval crashed (exit code "
                                + std::to_string(result.exitCode) + ")");
            break;

        case Hosting::WorkerEnd::exited:
            if (result.exitCode == 0 && succeeded)
            {
                judged.status = Validator::Status::passed;
                judged.passes = 1;
            }
            else
            {
                judged.status = Validator::Status::failed;
                judged.failures = 1;
                judged.messages.add("FAILED: auval exited with code "
                                    + std::to_string(result.exitCode)
                                    + " without AU VALIDATION SUCCEEDED");
            }
            break;
    }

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
