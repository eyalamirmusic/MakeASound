#include "WorkerProtocol.h"

#include <MakeASound/Hosting/Scan/WorkerProcess.h>

#include <Miro/Reflection/Serialize.h>

#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/Utils/Base64.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Strings.h>

#include <cstdio>

namespace MakeASound::Stressor
{

namespace
{
template <typename T>
std::optional<T> fromJson(const std::string& text)
{
    try
    {
        // Json::parse first: createFromJSONString answers defaults for malformed
        // input, which would read as an empty request.
        return Miro::createFromJSON<T>(Miro::Json::parse(text));
    }
    catch (...)
    {
        return std::nullopt;
    }
}
} // namespace

std::string requestJson(const WorkerRequest& request)
{
    return Miro::toJSONString(request);
}

std::string encodeRequest(const WorkerRequest& request)
{
    return eacp::Base64::encode(requestJson(request));
}

std::optional<WorkerRequest> decodeRequest(std::string_view argument)
{
    auto json = std::string();

    if (argument.starts_with('@'))
    {
        try
        {
            json = eacp::Files::readFile(eacp::FilePath(argument.substr(1)));
        }
        catch (...)
        {
            return std::nullopt;
        }
    }
    else
    {
        auto decoded = eacp::Base64::decode(argument);

        if (!decoded.has_value())
            return std::nullopt;

        json = std::move(*decoded);
    }

    auto request = fromJson<WorkerRequest>(json);

    if (!request.has_value() || request->jobs.empty())
        return std::nullopt;

    return request;
}

std::string encodeEvent(const Validator::Event& event)
{
    // No indent is Miro's compact form: no newline outside string literals,
    // which is what keeps an event on one line.
    return std::string(eventPrefix) + Miro::toJSONString(event);
}

std::optional<Validator::Event> decodeEventLine(std::string_view line)
{
    const auto marker = line.find(eventPrefix);

    if (marker == std::string_view::npos)
        return std::nullopt;

    auto json = line.substr(marker + eventPrefix.size());

    if (const auto end = json.find_first_of("\r\n"); end != std::string_view::npos)
        json = json.substr(0, end);

    return fromJson<Validator::Event>(std::string(json));
}

void printEvent(const Validator::Event& event)
{
    const auto line = encodeEvent(event);

    std::fflush(stdout);
    std::fputc('\n', stdout);
    std::fputs(line.c_str(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

std::optional<std::string> storedArgumentAfter(std::string_view argument)
{
    const auto& stored = eacp::Apps::getAppEnvironment().commandLineArgs;
    const auto count = static_cast<int>(stored.size());

    for (auto i = 1; i < count; ++i)
    {
        if (stored[i] != argument)
            continue;

        if (i + 1 < count)
            return stored[i + 1];

        return std::string();
    }

    return std::nullopt;
}

Vector<std::string> storedArguments()
{
    const auto& stored = eacp::Apps::getAppEnvironment().commandLineArgs;
    auto arguments = Vector<std::string>();

    for (auto i = 1; i < static_cast<int>(stored.size()); ++i)
        arguments.add(stored[i]);

    return arguments;
}

std::optional<int>
    runValidateWorkerIfRequested(const Hosting::FormatManager& formats,
                                 const Validator::Catalogue& catalogue,
                                 const Validator::EditorSupport& editors)
{
    const auto argument = storedArgumentAfter(validateArgument);

    if (!argument.has_value())
        return std::nullopt;

    const auto request = decodeRequest(*argument);

    if (!request.has_value())
    {
        eacp::Console::printError(eacp::Strings::concat(
            validateArgument, " needs a request: base64 JSON, or @<file>"));

        return static_cast<int>(ValidateWorkerExit::badRequest);
    }

    Hosting::prepareWorkerProcess();

    for (const auto& job: request->jobs)
        Validator::runJob(job,
                          catalogue,
                          formats,
                          printEvent,
                          {.name = Validator::validatorHostName},
                          editors);

    return static_cast<int>(ValidateWorkerExit::ok);
}

} // namespace MakeASound::Stressor
