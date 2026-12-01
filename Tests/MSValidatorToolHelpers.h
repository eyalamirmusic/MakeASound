#pragma once

// What the MSValidator tool suites share: the built binary run with arguments,
// a temp folder per case (ctest runs cases in parallel processes), the
// fixtures' bundles, and reading the reports the tool writes.

#include "TestFiles.h"

#include <MakeASound/Common/Common.h>

#include <Miro/JSON/Json.h>

#include <eacp/Core/Process/Process.h>
#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Files.h>

#include <NanoTest/NanoTest.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>

#ifndef MAKEASOUND_MSVALIDATOR
#error "MAKEASOUND_MSVALIDATOR must name the MSValidator executable"
#endif

namespace MSValidatorToolHelpers
{
namespace fs = std::filesystem;
using MakeASound::Vector;

struct ToolRun
{
    eacp::Processes::ProcessResult process;
    std::int64_t elapsedMs = 0;

    int exitCode() const { return process.exitCode; }
    const std::string& output() const { return process.output; }
};

// `environment` is added to this process's. A run with no arguments opens the
// window where one can show, so it passes EACP_HEADLESS=1 (headlessEnvironment)
// to get the command line's answer instead.
inline ToolRun runTool(const Vector<std::string>& arguments,
                       const Vector<eacp::Processes::EnvironmentVariable>&
                           environment = {})
{
    auto options = eacp::Processes::ProcessOptions();
    options.executable = MAKEASOUND_MSVALIDATOR;
    options.arguments = arguments;
    options.environment = environment;
    options.noWindow = true;

    const auto start = std::chrono::steady_clock::now();
    auto run = ToolRun();
    run.process = eacp::Processes::run(std::move(options));
    run.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start)
                        .count();

    return run;
}

inline Vector<eacp::Processes::EnvironmentVariable> headlessEnvironment()
{
    auto environment = Vector<eacp::Processes::EnvironmentVariable>();
    environment.add({"EACP_HEADLESS", "1"});
    return environment;
}

// A fresh, empty folder of the case's own.
inline fs::path caseFolder(const std::string& name)
{
    return TestFiles::freshFolder("MSValidatorToolTests", name);
}

inline std::string bundleIn(const char* folder, const char* name)
{
    return (fs::path(folder) / (std::string(name) + ".vst3")).string();
}

inline bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

// The JSON report a run wrote, or null when it wrote none that parses.
inline Miro::Json::Value readJson(const fs::path& path)
{
    try
    {
        return Miro::Json::parse(eacp::Files::readFile(eacp::FilePath(path)));
    }
    catch (...)
    {
        return {};
    }
}

// The test named `name` in a pluginval JSON report, or null.
inline const Miro::Json::Value* testIn(const Miro::Json::Value& report,
                                       std::string_view name)
{
    if (!report.isObject() || !report["tests"].isArray())
        return nullptr;

    for (const auto& test: report["tests"].asArray())
        if (test["name"].asString() == name)
            return &test;

    return nullptr;
}

inline std::string statusOf(const Miro::Json::Value& report, std::string_view name)
{
    const auto* test = testIn(report, name);
    return test != nullptr ? test->operator[]("status").asString() : "(missing)";
}

// Every message of the test named `name`, one per line.
inline std::string messagesOf(const Miro::Json::Value& report, std::string_view name)
{
    const auto* test = testIn(report, name);
    auto text = std::string();

    if (test != nullptr)
        for (const auto& message: test->operator[]("messages").asArray())
            text += message.asString() + "\n";

    return text;
}

// The number just before `marker` in the tool's summary line, or -1.
inline int numberBefore(const std::string& text, std::string_view marker)
{
    const auto at = text.rfind(marker);

    if (at == std::string::npos || at == 0)
        return -1;

    auto start = at;

    while (start > 0 && text[start - 1] >= '0' && text[start - 1] <= '9')
        --start;

    return start == at ? -1 : std::stoi(text.substr(start, at - start));
}

inline void printRun(const ToolRun& run)
{
    std::printf("exit %d after %lld ms\n%s\n%s\n",
                run.exitCode(),
                static_cast<long long>(run.elapsedMs),
                run.process.output.c_str(),
                run.process.errorOutput.c_str());
}

} // namespace MSValidatorToolHelpers
