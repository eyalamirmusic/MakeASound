# A listening test for voice processing (echo cancellation): plays a test signal,
# shows the microphone's level, and switches the voice-processing unit on and off.
add_executable(VoiceProbe
        Main.cpp
        TestSignal.cpp
        VoiceEngine.cpp
        VoicePanel.cpp)

target_link_libraries(VoiceProbe PRIVATE MakeASound eacp-ui eacp-gpu)

_makeasound_demo_app(VoiceProbe EACP_DEFAULTS
        NAME "MakeASound Voice"
        BUNDLE_ID "com.eyalamir.makeasound.voiceprobe"
        MIC_USAGE "MakeASound's voice probe listens to the microphone to show echo cancellation.")
