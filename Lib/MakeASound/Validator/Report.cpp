#include "Report.h"

#include <Miro/JSON/Json.h>

#include <chrono>
#include <cstdio>

namespace MakeASound::Validator
{

namespace
{
std::string secondsText(std::int64_t milliseconds)
{
    char text[32];
    std::snprintf(
        text, sizeof text, "%.3f", static_cast<double>(milliseconds) / 1000.0);
    return text;
}

std::string escapeXml(std::string_view text)
{
    auto escaped = std::string();
    escaped.reserve(text.size());

    for (auto character: text)
    {
        switch (character)
        {
            case '&':
                escaped += "&amp;";
                break;
            case '<':
                escaped += "&lt;";
                break;
            case '>':
                escaped += "&gt;";
                break;
            case '"':
                escaped += "&quot;";
                break;
            case '\'':
                escaped += "&apos;";
                break;
            default:
                // XML 1.0 has no form for the other control characters at all.
                if (static_cast<unsigned char>(character) < 0x20 && character != '\n'
                    && character != '\t' && character != '\r')
                    escaped += '?';
                else
                    escaped += character;
        }
    }

    return escaped;
}

std::string attribute(std::string_view name, std::string_view value)
{
    return " " + std::string(name) + "=\"" + escapeXml(value) + "\"";
}

std::string attribute(std::string_view name, int value)
{
    return attribute(name, std::to_string(value));
}

std::string joined(const Vector<std::string>& lines)
{
    auto text = std::string();

    for (const auto& line: lines)
        text += line + "\n";

    return text;
}

// The failure lines of a result, for a JUnit message: the expectations that
// failed, else the last line (an error's reason).
std::string failureMessage(const TestResult& result)
{
    for (const auto& line: result.messages)
        if (line.starts_with("FAILED: "))
            return line;

    return result.messages.empty() ? std::string(toString(result.status))
                                   : result.messages.back();
}

std::string pluginName(const Hosting::PluginDescription& plugin)
{
    return plugin.name.empty() ? plugin.path : plugin.name;
}

Summary addUp(const RunReport& report)
{
    auto total = Summary();

    for (const auto& plugin: report.plugins)
    {
        auto summary = summarise(plugin.results);
        total.tests += summary.tests;
        total.passed += summary.passed;
        total.failed += summary.failed;
        total.errors += summary.errors;
        total.skipped += summary.skipped;
    }

    return total;
}

Miro::Json::Value numbersOf(const Vector<double>& values)
{
    auto array = Miro::Json::Array();

    for (auto value: values)
        array.add(Miro::Json::Value(value));

    return array;
}

Miro::Json::Value numbersOf(const Vector<int>& values)
{
    auto array = Miro::Json::Array();

    for (auto value: values)
        array.add(Miro::Json::Value(value));

    return array;
}

Miro::Json::Value textsOf(const Vector<std::string>& values)
{
    auto array = Miro::Json::Array();

    for (const auto& value: values)
        array.add(Miro::Json::Value(value));

    return array;
}
} // namespace

Summary summarise(const Vector<TestResult>& results)
{
    auto summary = Summary();

    for (const auto& result: results)
    {
        switch (result.status)
        {
            case Status::passed:
                ++summary.passed;
                break;
            case Status::failed:
                ++summary.failed;
                break;
            case Status::error:
                ++summary.errors;
                break;
            case Status::skipped:
                ++summary.skipped;
                break;
        }
    }

    summary.tests = summary.passed + summary.failed + summary.errors;
    return summary;
}

PluginReport& RunReport::reportFor(const Hosting::PluginDescription& description)
{
    for (auto& plugin: plugins)
        if (plugin.plugin.path == description.path
            && plugin.plugin.classId == description.classId)
            return plugin;

    auto& added = plugins.create();
    added.plugin = description;
    return added;
}

std::string currentTimestamp()
{
    using namespace std::chrono;

    const auto now = floor<std::chrono::seconds>(system_clock::now());
    const auto today = floor<days>(now);
    const auto date = year_month_day(today);
    const auto time = hh_mm_ss(now - today);

    char text[32];
    std::snprintf(text,
                  sizeof text,
                  "%04d-%02u-%02uT%02d:%02d:%02dZ",
                  static_cast<int>(date.year()),
                  static_cast<unsigned>(date.month()),
                  static_cast<unsigned>(date.day()),
                  static_cast<int>(time.hours().count()),
                  static_cast<int>(time.minutes().count()),
                  static_cast<int>(time.seconds().count()));
    return text;
}

std::string toJUnitXml(const RunReport& report)
{
    const auto total = addUp(report);

    auto xml = std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    xml += "<testsuites" + attribute("name", "MSValidator")
           + attribute("tests", total.tests + total.skipped)
           + attribute("failures", total.failed) + attribute("errors", total.errors)
           + attribute("skipped", total.skipped)
           + attribute("time", secondsText(report.durationMs))
           + attribute("timestamp", report.startTime) + ">\n";

    for (const auto& plugin: report.plugins)
    {
        const auto summary = summarise(plugin.results);

        xml += "  <testsuite" + attribute("name", pluginName(plugin.plugin))
               + attribute("tests", summary.tests + summary.skipped)
               + attribute("failures", summary.failed)
               + attribute("errors", summary.errors)
               + attribute("skipped", summary.skipped)
               + attribute("time", secondsText(plugin.durationMs)) + ">\n";

        xml += "    <properties>\n";
        xml += "      <property" + attribute("name", "target")
               + attribute("value", plugin.plugin.path) + "/>\n";
        xml += "      <property" + attribute("name", "class_id")
               + attribute("value", plugin.plugin.classId) + "/>\n";
        xml += "      <property" + attribute("name", "strictness_level")
               + attribute("value", report.options.strictness) + "/>\n";
        xml += "      <property" + attribute("name", "seed")
               + attribute("value", std::to_string(report.options.seed)) + "/>\n";
        xml += "    </properties>\n";

        for (const auto& result: plugin.results)
        {
            xml += "    <testcase" + attribute("name", result.test)
                   + attribute("classname", "pluginval.validate")
                   + attribute("time", secondsText(result.durationMs)) + ">\n";

            const auto log = escapeXml(joined(result.messages));

            switch (result.status)
            {
                case Status::passed:
                    break;
                case Status::failed:
                    xml += "      <failure"
                           + attribute("message", failureMessage(result)) + ">" + log
                           + "</failure>\n";
                    break;
                case Status::error:
                    xml += "      <error"
                           + attribute("message", failureMessage(result)) + ">" + log
                           + "</error>\n";
                    break;
                case Status::skipped:
                    xml += "      <skipped"
                           + attribute("message", failureMessage(result)) + "/>\n";
                    break;
            }

            if (result.status != Status::skipped && !log.empty())
                xml += "      <system-out>" + log + "</system-out>\n";

            xml += "    </testcase>\n";
        }

        // Ant's schema puts a suite's own output after its testcases.
        if (!plugin.warnings.empty())
            xml += "    <system-err>" + escapeXml(joined(plugin.warnings))
                   + "</system-err>\n";

        xml += "  </testsuite>\n";
    }

    xml += "</testsuites>\n";
    return xml;
}

std::string toPluginvalJson(const RunReport& report, int pluginIndex)
{
    using Miro::Json::Value;

    if (pluginIndex < 0 || pluginIndex >= report.plugins.size())
        return {};

    const auto& plugin = report.plugins[pluginIndex];
    const auto summary = summarise(plugin.results);
    const auto& options = report.options;

    auto properties = Miro::Json::Object();
    properties["strictness_level"] = Value(options.strictness);
    properties["seed"] = Value(options.seed);
    properties["repeat"] = Value(options.repeats);
    properties["randomise"] = Value(options.randomise);
    properties["timeout_ms"] = Value(options.timeoutMs);
    properties["sample_rates"] = numbersOf(options.sampleRates);
    properties["block_sizes"] = numbersOf(options.blockSizes);
    properties["disabled_tests"] = textsOf(options.disabledTests);
    properties["skip_gui_tests"] = Value(options.skipGuiTests);
    properties["format"] =
        Value(std::string(Miro::enumToString(plugin.plugin.format)));
    properties["plugin_name"] = Value(plugin.plugin.name);
    properties["class_id"] = Value(plugin.plugin.classId);

    auto counts = Miro::Json::Object();
    counts["tests"] = Value(summary.tests);
    counts["passed"] = Value(summary.passed);
    counts["failed"] = Value(summary.failed);
    counts["errors"] = Value(summary.errors);
    counts["skipped"] = Value(summary.skipped);

    auto tests = Miro::Json::Array();

    for (const auto& result: plugin.results)
    {
        auto test = Miro::Json::Object();
        test["name"] = Value(result.test);
        test["status"] = Value(std::string(toString(result.status)));
        test["duration_ms"] = Value(result.durationMs);
        test["messages"] = textsOf(result.messages);
        test["seed"] = Value(result.seed);
        test["repeat"] = Value(result.repeat);
        tests.add(Value(std::move(test)));
    }

    auto root = Miro::Json::Object();
    root["pluginval_version"] = Value(std::string(validatorVersion));
    root["command"] = Value(report.command);
    root["target"] = Value(plugin.plugin.path);
    root["start_time"] = Value(report.startTime);
    root["duration_ms"] = Value(plugin.durationMs);
    root["properties"] = Value(std::move(properties));
    root["summary"] = Value(std::move(counts));
    root["tests"] = Value(std::move(tests));
    root["warnings"] = textsOf(plugin.warnings);

    return Miro::Json::print(Value(std::move(root)), 2);
}

std::string toTextLog(const RunReport& report)
{
    auto text = std::string(validatorVersion) + "\n";

    if (!report.command.empty())
        text += "Command: " + report.command + "\n";

    text += "Started: " + report.startTime + "\n";
    text += "Strictness: " + std::to_string(report.options.strictness)
            + ", seed: " + std::to_string(report.options.seed) + "\n";

    for (const auto& plugin: report.plugins)
    {
        text += "\n=== " + pluginName(plugin.plugin) + " ("
                + std::string(Miro::enumToString(plugin.plugin.format)) + ", "
                + plugin.plugin.path + ")\n";

        for (const auto& result: plugin.results)
        {
            text += "-- " + result.test + ": " + std::string(toString(result.status))
                    + " (" + std::to_string(result.durationMs) + " ms";

            if (result.repeat > 0)
                text += ", repeat " + std::to_string(result.repeat + 1);

            text += ")\n";

            for (const auto& line: result.messages)
                text += "   " + line + "\n";
        }

        for (const auto& warning: plugin.warnings)
            text += "Warning: " + warning + "\n";

        const auto summary = summarise(plugin.results);
        text += "Summary: " + std::to_string(summary.passed) + " passed, "
                + std::to_string(summary.failed) + " failed, "
                + std::to_string(summary.errors) + " errors, "
                + std::to_string(summary.skipped) + " skipped\n";
    }

    const auto total = addUp(report);
    text += "\nAll plugins: " + std::to_string(total.passed) + " passed, "
            + std::to_string(total.failed) + " failed, "
            + std::to_string(total.errors) + " errors, "
            + std::to_string(total.skipped) + " skipped in "
            + secondsText(report.durationMs) + " s\n";
    return text;
}

} // namespace MakeASound::Validator
