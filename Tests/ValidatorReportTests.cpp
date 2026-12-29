// The validator library's parts that need no plugin: its random sequences, the
// sample counters, job planning, events as JSON, and the reports' shapes
// (the JSON keys, JUnit's elements and escaping).

#include <MakeASound/Validator/MakeASoundValidator.h>

#include <Miro/JSON/Json.h>
#include <Miro/Reflection/Serialize.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <limits>
#include <string>

namespace ValidatorReportTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Validator;

namespace
{
Hosting::PluginDescription fakePlugin(std::string name)
{
    auto plugin = Hosting::PluginDescription();
    plugin.name = name;
    plugin.path = "/Plugins/" + name + ".vst3";
    plugin.classId = "0123456789ABCDEF0123456789ABCDEF";
    return plugin;
}

Catalogue fakeCatalogue()
{
    auto catalogue = Catalogue();
    catalogue.add({.name = "One", .level = 1, .run = [](TestContext&) {}});
    catalogue.add({.name = "Five", .level = 5, .run = [](TestContext&) {}});
    catalogue.add(
        {.name = "Gui", .level = 2, .needsGui = true, .run = [](TestContext&) {}});
    catalogue.add({.name = "ClapOnly",
                   .level = 1,
                   .formats = {PluginFormat::CLAP},
                   .run = [](TestContext&) {}});
    return catalogue;
}

TestResult resultOf(std::string test, Status status, Vector<std::string> messages)
{
    auto result = TestResult();
    result.test = std::move(test);
    result.status = status;
    result.durationMs = 12;
    result.seed = 7;
    result.messages = std::move(messages);
    return result;
}

RunReport sampleReport()
{
    auto report = RunReport();
    report.command = "Stressor --strictness-level 5 <plugin>";
    report.startTime = "2026-11-30T12:00:00Z";
    report.durationMs = 1500;
    report.options.seed = 7;

    auto& plugin = report.reportFor(fakePlugin("Fake & <Co>"));
    plugin.durationMs = 1400;
    plugin.results.add(resultOf("Plugin info", Status::passed, {"Name: Fake"}));
    plugin.results.add(
        resultOf("Audio processing",
                 Status::failed,
                 {"FAILED: 3 NaN samples out at 44100 Hz, 64 samples"}));
    plugin.results.add(resultOf("Plugin state", Status::error, {"could not load"}));
    plugin.results.add(resultOf(
        "Allocations during process", Status::skipped, {"skipped: no interposer"}));
    return report;
}

bool contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}
} // namespace

auto tRandom = test("ValidatorReport/aSeedReplaysItsSequence") = []
{
    auto a = Random(seedFor(99, "Audio processing", 0));
    auto b = Random(seedFor(99, "Audio processing", 0));
    auto inRange = true;

    for (auto i = 0; i < 1000; ++i)
    {
        const auto value = a.nextBipolar();
        check(value == b.nextBipolar());
        inRange = inRange && value >= -1.f && value < 1.f;
    }

    check(inRange);

    // Every test, every repeat and every run seed gets a sequence of its own.
    check(seedFor(99, "Audio processing", 0) != seedFor(99, "Plugin state", 0));
    check(seedFor(99, "Audio processing", 0) != seedFor(99, "Audio processing", 1));
    check(seedFor(99, "Audio processing", 0) != seedFor(98, "Audio processing", 0));

    check(resolveSeed(1234) == 1234);
    check(resolveSeed(0) > 0);
};

auto tSamples = test("ValidatorReport/theCountersFindBadSamples") = []
{
    auto buffer = Buffer(2, 8);
    buffer.clear();
    buffer.getChannelPointer(0)[1] = std::numeric_limits<float>::quiet_NaN();
    buffer.getChannelPointer(1)[2] = std::numeric_limits<float>::infinity();
    buffer.getChannelPointer(1)[3] = -std::numeric_limits<float>::infinity();
    buffer.getChannelPointer(1)[4] = std::numeric_limits<float>::denorm_min();

    check(countNaNs(buffer) == 1);
    check(countInfs(buffer) == 2);
    check(countSubnormals(buffer) == 1);

    auto random = Random(1);
    fillNoise(buffer, random);
    check(countNaNs(buffer) + countInfs(buffer) == 0);
};

auto tPlan = test("ValidatorReport/planningKeepsWhatRunsAndRepeats") = []
{
    const auto catalogue = fakeCatalogue();
    auto options = Options();
    options.seed = 5;
    options.strictness = 4;
    options.repeats = 2;

    const auto plugin = fakePlugin("Fake");
    auto jobs = planJobs(catalogue, {plugin}, options);

    // "One" and "Gui"; "Five" is above the strictness, "ClapOnly" another format.
    check(jobs.size() == 4);
    check(jobs[0].test == "One" && jobs[0].repeat == 0);
    check(jobs[1].test == "One" && jobs[1].repeat == 1);
    check(jobs[2].test == "Gui");
    check(jobs[0].seed == 5);

    options.skipGuiTests = true;
    options.disabledTests = {"One"};
    check(planJobs(catalogue, {plugin}, options).empty());

    // Shuffled by the seed: the same seed gives the same order.
    auto shuffled = Options();
    shuffled.seed = 77;
    shuffled.repeats = 8;
    shuffled.randomise = true;
    auto first = planJobs(catalogue, {plugin}, shuffled);
    auto second = planJobs(catalogue, {plugin}, shuffled);
    check(first.size() == second.size());

    for (auto i = 0; i < first.size(); ++i)
        check(first[i].test == second[i].test
              && first[i].repeat == second[i].repeat);

    check(reasonNotToRun(catalogue[1], plugin, options).find("strictness")
          != std::string::npos);
};

auto tEventJson = test("ValidatorReport/eventsAndJobsCrossAsJson") = []
{
    auto event = Event();
    event.kind = EventKind::finished;
    event.test = "Audio processing";
    event.text = "FAILED: \"quoted\"\nand a second line";
    event.status = Status::failed;
    event.failures = 3;
    event.durationMs = 1234;
    event.seed = 987654321012345;

    const auto json = Miro::toJSONString(event);
    check(json.find('\n') == std::string::npos);
    check(contains(json, "\"finished\""));
    check(contains(json, "\"failed\""));

    const auto back = Miro::createFromJSON<Event>(Miro::Json::parse(json));
    check(back.kind == event.kind);
    check(back.text == event.text);
    check(back.status == event.status);
    check(back.failures == 3);
    check(back.seed == event.seed);

    auto job = Job();
    job.test = "Plugin state";
    job.plugin = fakePlugin("Fake");
    job.options.strictness = 9;
    job.options.disabledTests = {"Fuzz parameters"};
    job.seed = 11;

    const auto jobBack =
        Miro::createFromJSON<Job>(Miro::Json::parse(Miro::toJSONString(job)));
    check(jobBack.test == job.test);
    check(jobBack.plugin.classId == job.plugin.classId);
    check(jobBack.options.strictness == 9);
    check(jobBack.options.disabledTests.size() == 1);
    check(jobBack.options.blockSizes.size() == job.options.blockSizes.size());
    check(jobBack.seed == 11);
};

auto tCrash = test("ValidatorReport/aJobThatNeverFinishedIsAnError") = []
{
    auto builder = ResultBuilder();

    auto started = Event();
    started.kind = EventKind::started;
    started.test = "Fuzz parameters";
    started.seed = 3;
    builder.add(started);

    auto line = Event();
    line.kind = EventKind::log;
    line.text = "round 1";
    builder.add(line);

    check(!builder.isFinished());
    builder.finishAsError("the worker crashed", 50);

    check(builder.isFinished());
    check(builder.result().status == Status::error);
    check(builder.result().test == "Fuzz parameters");
    check(builder.result().messages.size() == 2);
    check(builder.result().messages.back() == "the worker crashed");
};

auto tJsonReport = test("ValidatorReport/theJsonReportHasItsShape") = []
{
    const auto report = sampleReport();
    const auto json = Miro::Json::parse(toJsonReport(report, 0));

    check(json.isObject());

    for (auto key: {"stressor_version",
                    "command",
                    "target",
                    "start_time",
                    "duration_ms",
                    "properties",
                    "summary",
                    "tests"})
        check(json.asObject().count(key) == 1);

    check(json["target"].asString() == "/Plugins/Fake & <Co>.vst3");
    check(json["start_time"].asString() == "2026-11-30T12:00:00Z");
    check(json["duration_ms"].asInteger() == 1400);
    check(json["properties"]["strictness_level"].asInteger() == 5);
    check(json["properties"]["seed"].asInteger() == 7);

    const auto& summary = json["summary"];
    check(summary["tests"].asInteger() == 3);
    check(summary["passed"].asInteger() == 1);
    check(summary["failed"].asInteger() == 1);
    check(summary["errors"].asInteger() == 1);
    check(summary["skipped"].asInteger() == 1);

    const auto& tests = json["tests"];
    check(tests.isArray() && tests.asArray().size() == 4);
    check(tests[1]["name"].asString() == "Audio processing");
    check(tests[1]["status"].asString() == "failed");
    check(tests[1]["duration_ms"].asInteger() == 12);
    check(tests[1]["messages"].isArray());
    check(tests[3]["status"].asString() == "skipped");

    check(toJsonReport(report, 1).empty());
};

// The report's arrays go through Miro: ints must stay ints, doubles doubles,
// and an empty list `[]`, exactly as an array built by hand prints.
auto tJsonArrays = test("ValidatorReport/theJsonArraysPrintAsBuiltByHand") = []
{
    auto byHand = [](const auto& values)
    {
        auto array = Miro::Json::Array();

        for (const auto& value: values)
            array.add(Miro::Json::Value(value));

        return Miro::Json::print(Miro::Json::Value(std::move(array)), 2);
    };

    auto viaMiro = [](const auto& values)
    { return Miro::Json::print(Miro::toJSON(values), 2); };

    const auto options = Options();
    const auto fractions = Vector<double> {44100.5, 0.25};
    const auto texts = Vector<std::string> {"a", "<b>"};
    const auto none = Vector<std::string>();

    check(viaMiro(options.sampleRates) == byHand(options.sampleRates));
    check(viaMiro(options.blockSizes) == byHand(options.blockSizes));
    check(viaMiro(fractions) == byHand(fractions));
    check(viaMiro(texts) == byHand(texts));
    check(viaMiro(none) == byHand(none));
    check(viaMiro(none) == "[]");

    const auto json = Miro::Json::parse(toJsonReport(sampleReport(), 0));
    check(json["properties"]["block_sizes"][0].isInteger());
    check(json["properties"]["disabled_tests"].isArray());
    check(json["properties"]["disabled_tests"].asArray().empty());
};

auto tJUnit = test("ValidatorReport/theJUnitReportHasItsShape") = []
{
    const auto xml = toJUnitXml(sampleReport());

    check(xml.starts_with("<?xml"));
    check(contains(xml,
                   "<testsuites name=\"Stressor\" tests=\"4\" failures=\"1\" "
                   "errors=\"1\" skipped=\"1\""));
    check(contains(xml, "<testsuite name=\"Fake &amp; &lt;Co&gt;\""));
    check(contains(xml, "classname=\"stressor.validate\""));
    check(contains(xml,
                   "<testcase name=\"Audio processing\" "
                   "classname=\"stressor.validate\" time=\"0.012\">"));
    check(contains(xml, "<failure message=\"FAILED: 3 NaN samples out"));
    check(contains(xml, "<error message=\"could not load\""));
    check(contains(xml, "<skipped message=\"skipped: no interposer\"/>"));
    check(contains(xml, "</testsuites>"));
};

// A plugin's warnings (a worker that crashed after its last test) count as no
// test: the JSON lists them in "warnings" beside an unchanged summary, JUnit in
// the suite's own system-err after its testcases, the text log on lines of
// their own. With none, the JSON's array is empty and JUnit has no system-err.
auto tWarnings = test("ValidatorReport/warningsAreReportedOutsideTheTests") = []
{
    auto report = sampleReport();
    report.plugins[0].warnings.add("the worker crashed (signal 11) <at exit>");

    const auto json = Miro::Json::parse(toJsonReport(report, 0));
    check(json["warnings"].isArray());
    check(json["warnings"].asArray().size() == 1);
    check(json["warnings"][0].asString() == "the worker crashed (signal 11) <at exit>");
    check(json["summary"]["tests"].asInteger() == 3);
    check(json["summary"]["errors"].asInteger() == 1);

    const auto xml = toJUnitXml(report);
    check(contains(xml,
                   "<testsuites name=\"Stressor\" tests=\"4\" failures=\"1\" "
                   "errors=\"1\" skipped=\"1\""));
    check(contains(xml,
                   "    </testcase>\n"
                   "    <system-err>the worker crashed (signal 11) &lt;at "
                   "exit&gt;\n</system-err>\n"
                   "  </testsuite>\n"));

    check(contains(toTextLog(report),
                   "Warning: the worker crashed (signal 11) <at exit>\n"));

    const auto clean = sampleReport();
    const auto cleanJson = Miro::Json::parse(toJsonReport(clean, 0));
    check(cleanJson["warnings"].isArray());
    check(cleanJson["warnings"].asArray().empty());
    check(!contains(toJUnitXml(clean), "system-err"));
};

auto tTimestamp = test("ValidatorReport/timestampsAreIso8601Utc") = []
{
    const auto stamp = currentTimestamp();

    check(stamp.size() == 20);
    check(stamp[4] == '-' && stamp[7] == '-' && stamp[10] == 'T');
    check(stamp[13] == ':' && stamp[16] == ':' && stamp.back() == 'Z');
};

} // namespace ValidatorReportTests
