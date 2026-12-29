add_executable(AudioProbe
        Main.cpp
        Analyser.cpp
        AudioEngine.cpp
        Probes.cpp
        ProbePanel.cpp
        SpectrumView.cpp)

# The bundle check is the one platform-specific piece left: the session itself is
# MakeASound's to report now.
if (IOS)
    target_sources(AudioProbe PRIVATE AudioSession-iOS.mm)
    target_link_libraries(AudioProbe PRIVATE "-framework Foundation")
else ()
    target_sources(AudioProbe PRIVATE AudioSession.cpp)
endif ()

target_link_libraries(AudioProbe PRIVATE MakeASound eacp-ui eacp-gpu)

_makeasound_demo_app(AudioProbe EACP_DEFAULTS
        NAME "MakeASound Probe"
        BUNDLE_ID "com.eyalamir.makeasound.audioprobe"
        MIC_USAGE "MakeASound's probe opens a capture stream to show what asking for one costs.")
