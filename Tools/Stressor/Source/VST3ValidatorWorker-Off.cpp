#include "VST3ValidatorWorker.h"
#include "External.h"

#include <eacp/Core/App/AppEnvironment.h>
#include <eacp/Core/App/Args.h>

#include <iostream>

namespace MakeASound::Stressor
{

std::optional<int> runVST3ValidatorIfRequested()
{
    const auto& stored = eacp::Apps::getAppEnvironment().commandLineArgs;

    if (stored.size() < 2 || stored[1] != vst3ValidatorArgument)
        return std::nullopt;

    std::cerr << "Stressor: " << vst3ValidatorUnavailableReason() << '\n';
    return eacp::Args::badArguments;
}

} // namespace MakeASound::Stressor
