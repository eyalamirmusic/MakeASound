#include "VoiceProcessing.h"

namespace MakeASound
{

namespace
{
bool selectsByDevice(const std::optional<StreamParameters>& params)
{
    return !params.has_value() || params->selection == DeviceSelection::Device;
}
} // namespace

bool wantsVoiceProcessing(const StreamConfig& config)
{
    return config.voiceProcessing.enabled;
}

Error validateVoiceProcessingConfig(const StreamConfig& config)
{
    if (!wantsVoiceProcessing(config))
        return Error::NoError;

    if (!isVoiceProcessingAvailable())
        return Error::NOT_SUPPORTED;

    if (!config.input.has_value())
        return Error::NO_DEVICES_FOUND;

    if (!selectsByDevice(config.input) || !selectsByDevice(config.output))
        return Error::NOT_SUPPORTED;

    if (config.lossPolicy != DeviceLossPolicy::Recover)
        return Error::NOT_SUPPORTED;

    if (config.sampleRate < 0 || config.maxBlockSize < 0)
        return Error::INVALID_PARAMETER;

    return Error::NoError;
}

SessionConfig makeVoiceSessionConfig(const SessionConfig& base)
{
    auto session = base;
    session.category = SessionCategory::PlayAndRecord;
    session.options.defaultToSpeaker = true;

    if (!session.mode.has_value() || *session.mode == SessionMode::Default)
        session.mode = SessionMode::VoiceChat;

    return session;
}

} // namespace MakeASound
