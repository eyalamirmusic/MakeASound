# Speech to text by hand: a Speak button, an "On device only" checkbox and a text
# field that fills as you talk, through MakeASoundSpeech and its microphone.
add_executable(SpeechProbe Main.cpp)

target_link_libraries(SpeechProbe PRIVATE MakeASoundSpeech eacp-ui eacp-gpu)

_makeasound_demo_app(SpeechProbe EACP_DEFAULTS
        NAME "MakeASound Speech"
        BUNDLE_ID "com.eyalamir.makeasound.speechprobe"
        MIC_USAGE "MakeASound's speech probe listens to the microphone to turn what you say into text.")

eacp_add_plist_entries(SpeechProbe NSSpeechRecognitionUsageDescription
        "MakeASound's speech probe turns what you say into text.")
