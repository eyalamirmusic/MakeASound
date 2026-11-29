# A listening test for voice processing (echo cancellation): plays a test signal,
# shows the microphone's level, and switches the voice-processing unit on and off.
add_executable(VoiceProbe
        Main.cpp
        TestSignal.cpp
        VoiceEngine.cpp
        VoicePanel.cpp)

target_link_libraries(VoiceProbe PRIVATE MakeASound eacp-ui eacp-gpu)

set(BUNDLE_ID "com.eyalamir.makeasound.voiceprobe")

set_target_properties(VoiceProbe PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "MakeASound Voice"
        MACOSX_BUNDLE_GUI_IDENTIFIER ${BUNDLE_ID}
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${BUNDLE_ID})

eacp_set_gui_subsystem(VoiceProbe)
set_default_target_setting(VoiceProbe)

eacp_add_plist_entries(VoiceProbe NSMicrophoneUsageDescription
        "MakeASound's voice probe listens to the microphone to show echo cancellation.")

set_makeasound_target_settings(VoiceProbe)
