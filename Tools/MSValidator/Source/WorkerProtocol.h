#pragma once

#include <MakeASound/Validator/Runner.h>

#include <Miro/Reflection/ReflectMacro.h>

#include <optional>
#include <string>
#include <string_view>

namespace MakeASound::MSValidator
{

// The validation worker protocol: MSValidator relaunched as
//
//     MSValidator --makeasound-validate <request>
//
// runs the request's jobs in order, in its own process, and writes each Event of
// each job to stdout the moment it happens, as one line:
//
//     MAKEASOUND_VALIDATE:{"kind":"started","test":"Audio processing",...}
//
// flushed, so a worker that crashes mid-test has already said which test it was
// in and everything that test logged. The parent folds the lines back with
// Validator::ResultBuilder, exactly as the in-process Runner does.
//
// A request is a list of jobs: one job is the per-test mode, every job of one
// plugin the per-plugin mode. It travels as base64 of its compact JSON, or, too
// long for a command line, as "@<file>" naming a file holding the JSON.
//
// The worker exits 0 once it has run every job, whatever the results; a
// non-zero exit or a signal means the process died, and the parent pins that on
// the test that had started and not finished. Like the scan protocol (Apps/
// ScanProtocol), it lives with its tool: nothing in Lib/ depends on it.

inline constexpr auto validateArgument = std::string_view("--makeasound-validate");

// MSValidator --makeasound-aaxval <bundle> --aax-tools <folder>: aaxval over one
// .aaxplugin in DigiShell, reported as one job named "aaxval" in the same events.
inline constexpr auto aaxvalArgument = std::string_view("--makeasound-aaxval");

// Starts every event line. Plugins print, so the marker is looked for anywhere
// in a line, after whatever a plugin left without a newline.
inline constexpr auto eventPrefix = std::string_view("MAKEASOUND_VALIDATE:");

// A request longer than this, in base64, travels in a file (Windows caps a
// command line at 32767 characters).
inline constexpr auto longestInlineRequest = 8000;

enum class ValidateWorkerExit
{
    ok = 0, // every job ran
    badRequest = 2 // no request, or one that does not decode
};

struct WorkerRequest
{
    MIRO_REFLECT(jobs)

    Vector<Validator::Job> jobs;
};

// The request as base64 of its compact JSON.
std::string encodeRequest(const WorkerRequest& request);

// A request from encodeRequest's text, or from "@<file>" holding its JSON.
std::optional<WorkerRequest> decodeRequest(std::string_view argument);

// The JSON a request file holds.
std::string requestJson(const WorkerRequest& request);

// One event line, without its newline.
std::string encodeEvent(const Validator::Event& event);

// The event on a line of a worker's stdout, or nullopt for anything else (a
// plugin's own output).
std::optional<Validator::Event> decodeEventLine(std::string_view line);

// Writes the event's line to stdout on a line of its own, and flushes: the
// plugin may have left half a line in stdout's buffer.
void printEvent(const Validator::Event& event);

// Runs the request when the stored command line asks for one (eacp's
// runConsole stored it), and answers the exit code; nullopt when it does not.
// On this thread, which must be the message thread with eacp's event loop.
// `editors` is what the editor tests open editors with (Validator::runJob).
std::optional<int>
    runValidateWorkerIfRequested(const Hosting::FormatManager& formats,
                                 const Validator::Catalogue& catalogue,
                                 const Validator::EditorSupport& editors = {});

// The value after `argument` in the stored command line: nullopt when it is
// absent, empty when nothing follows it.
std::optional<std::string> storedArgumentAfter(std::string_view argument);

} // namespace MakeASound::MSValidator
