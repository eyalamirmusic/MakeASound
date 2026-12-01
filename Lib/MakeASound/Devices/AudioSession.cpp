#include "AudioSession.h"

namespace MakeASound
{

std::string getSessionCategoryName(SessionCategory category)
{
    switch (category)
    {
        case SessionCategory::Playback:
            return "Playback";
        case SessionCategory::Record:
            return "Record";
        case SessionCategory::PlayAndRecord:
            return "PlayAndRecord";
        case SessionCategory::Ambient:
            return "Ambient";
    }

    return {};
}

std::string getSessionModeName(SessionMode mode)
{
    switch (mode)
    {
        case SessionMode::Default:
            return "Default";
        case SessionMode::VoiceChat:
            return "VoiceChat";
        case SessionMode::VideoChat:
            return "VideoChat";
        case SessionMode::SpokenAudio:
            return "SpokenAudio";
        case SessionMode::Measurement:
            return "Measurement";
    }

    return {};
}

} // namespace MakeASound
