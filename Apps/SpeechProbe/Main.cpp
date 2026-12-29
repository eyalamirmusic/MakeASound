#include <MakeASound/Speech/MakeASoundSpeech.h>

#include <eacp/Core/Core.h>
#include <eacp/Graphics/Graphics.h>
#include <eacp/UI/UI.h>

// Speech::Recognizer by hand: press Speak, say something, and the transcript fills
// the text field as you talk; press Stop (or pause) for the final one. The first
// press asks for speech recognition and the microphone. On device only keeps the
// audio off Apple's servers, where the locale has a model.

namespace SpeechProbe
{
namespace Speech = MakeASound::Speech;
namespace UI = eacp::UI;

namespace
{
std::string describe(Speech::ErrorCode code)
{
    switch (code)
    {
        case Speech::ErrorCode::Unsupported:
            return "no speech recognition on this platform";
        case Speech::ErrorCode::MissingUsageDescription:
            return "the Info.plist lacks a usage description";
        case Speech::ErrorCode::NotAuthorized:
            return "not authorized";
        case Speech::ErrorCode::LocaleUnsupported:
            return "this locale is not supported";
        case Speech::ErrorCode::OnDeviceUnavailable:
            return "no on-device model for this locale";
        case Speech::ErrorCode::RecognizerUnavailable:
            return "the recognizer is unavailable right now";
        case Speech::ErrorCode::AudioSession:
            return "the audio session could not record";
        case Speech::ErrorCode::AudioInput:
            return "the microphone could not be opened";
        case Speech::ErrorCode::NoSpeech:
            return "nothing was heard";
        case Speech::ErrorCode::RecognitionFailed:
            return "recognition failed";
    }

    return {};
}

std::string getInitialStatus()
{
    if (!Speech::isSupported())
        return "Speech recognition is not supported here";

    return Speech::isAvailable() ? "Press Speak and say something"
                                 : "No recognizer for your locale right now";
}

struct Content final : UI::Component
{
    Content()
    {
        speak.onClick = [this] { toggle(); };
        addAndMakeVisible(speak);

        onDevice.setChecked(false);
        addAndMakeVisible(onDevice);

        transcript.setPlaceholder("Your words appear here");
        addAndMakeVisible(transcript);

        status.setFontSize(13.f);
        addAndMakeVisible(status);

        recognizer.onTranscript = [this](const Speech::Transcript& heard)
        {
            transcript.setText(heard.text);

            if (heard.isFinal && heard.confidence)
                status.setText(eacp::Strings::format("Final, confidence {:.2f}",
                                                     *heard.confidence));
        };

        recognizer.onError = [this](const Speech::Error& error)
        { status.setText("Stopped: " + describe(error.code)); };

        recognizer.onEnded = [this] { speak.setText("Speak"); };
    }

    void paint(UI::Graphics& g) override
    {
        g.fillAll(getHostTheme().get(UI::ThemeKeys::background));
    }

    void resized() override
    {
        auto area = getLocalBounds().inset(24.f);
        auto row = area.removeFromTop(36.f);

        speak.setBounds(row.removeFromLeft(120.f));
        row.removeFromLeft(16.f);
        onDevice.setBounds(row);

        area.removeFromTop(16.f);
        transcript.setBounds(area.removeFromTop(36.f));
        area.removeFromTop(12.f);
        status.setBounds(area.removeFromTop(24.f));
    }

private:
    void toggle()
    {
        if (recognizer.isRunning())
        {
            recognizer.stop();
            status.setText("Finishing...");
            return;
        }

        // Unauthorized, the session ends at once with NotAuthorized, which the
        // status line then says.
        Speech::requestAuthorization(Speech::AudioInput::Microphone,
                                     [this](Speech::Authorization) { start(); });
    }

    void start()
    {
        auto options = Speech::RecognitionOptions {};
        options.requireOnDevice = onDevice.isChecked();
        options.addPunctuation = true;

        if (recognizer.start(options))
        {
            speak.setText("Stop");
            status.setText("Listening...");
        }
    }

    Speech::Recognizer recognizer;
    UI::Button speak {"Speak"};
    UI::Checkbox onDevice {"On device only"};
    UI::TextEditor transcript;
    UI::Label status {getInitialStatus()};
};

eacp::Graphics::WindowOptions makeOptions()
{
    auto options = eacp::Graphics::WindowOptions {};
    options.title = "MakeASound speech probe";
    options.width = 640;
    options.height = 240;

    return options;
}
} // namespace

struct App
{
    UI::HostFor<Content> host {{.fontPointSize = 13.f}};
    eacp::Graphics::Window window {host, makeOptions()};
};
} // namespace SpeechProbe

int main()
{
    return eacp::Apps::run<SpeechProbe::App>();
}
