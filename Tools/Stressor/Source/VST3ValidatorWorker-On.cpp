#include "VST3ValidatorWorker.h"
#include "External.h"

#include <eacp/Core/App/AppEnvironment.h>

#include <validator.h>

#include <iostream>
#include <string>
#include <vector>

// What the SDK's main.cpp defines and this worker replaces: the module handle
// moduleinit.cpp reads, nothing for an executable.
void* moduleHandle = nullptr;
extern bool InitModule();
extern bool DeinitModule();

namespace MakeASound::Stressor
{

std::optional<int> runVST3ValidatorIfRequested()
{
    const auto& stored = eacp::Apps::getAppEnvironment().commandLineArgs;

    if (stored.size() < 2 || stored[1] != vst3ValidatorArgument)
        return std::nullopt;

    // The validator's argv: the program, then everything after the flag, in
    // UTF-8 as eacp recovered it (what the SDK's wmain converted to).
    auto arguments = std::vector<std::string> {stored[0]};

    for (auto i = 2; i < static_cast<int>(stored.size()); ++i)
        arguments.push_back(stored[i]);

    auto argv = std::vector<char*>();

    for (auto& argument: arguments)
        argv.push_back(argument.data());

    argv.push_back(nullptr);

    InitModule();
    const auto result =
        Steinberg::Vst::Validator(static_cast<int>(arguments.size()), argv.data())
            .run();
    DeinitModule();

    std::cout.flush();
    return result;
}

} // namespace MakeASound::Stressor
