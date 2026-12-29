# The view and its scenes, apart from the plugin so that the snapshot tool and the
# tests, which define no module, draw them too.
add_library(VisualizerScenes STATIC
        AnalysisFeed.cpp
        AudioTap.cpp
        PostProcess.cpp
        SceneRegistry.cpp
        VisualizerRenderer.cpp
        VisualizerView.cpp
        Scenes/SpectrumScene.cpp
        Scenes/TerrainScene.cpp
        Scenes/RadialScene.cpp
        Scenes/ParticlesScene.cpp
        Scenes/LiquidScene.cpp)

target_link_libraries(VisualizerScenes PUBLIC MakeASoundGPU eacp-graphics)
set_target_properties(VisualizerScenes PROPERTIES POSITION_INDEPENDENT_CODE ON)
makeasound_library_settings(VisualizerScenes)

# The plugin and its editor without describeModule(), which the tests define.
add_library(VisualizerCore STATIC
        SceneSelector.cpp
        VisualizerEditor.cpp
        VisualizerPlugin.cpp)

# eacp's Graphics::Font exists on Apple and Windows only.
if (APPLE OR WIN32)
    target_sources(VisualizerCore PRIVATE FallbackMessage.cpp)
else ()
    target_sources(VisualizerCore PRIVATE FallbackMessage-Default.cpp)
endif ()

target_link_libraries(VisualizerCore PUBLIC VisualizerScenes MakeASoundPluginUI)
set_target_properties(VisualizerCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
makeasound_library_settings(VisualizerCore)

makeasound_add_plugin(Visualizer
        FORMATS Standalone VST3 AU AUv3 AAX CLAP
        OUTPUT_NAME "MakeASound Visualizer"
        SOURCES VisualizerModule.cpp)

target_link_libraries(Visualizer PUBLIC VisualizerCore)

if (MAKEASOUND_DESCRIBE_BUILD OR IOS OR ANDROID OR EMSCRIPTEN)
    return()
endif ()

# Synthetic music through the editor's view, without a window or a host.
add_library(VisualizerHeadless STATIC
        Snapshot/HeadlessVisualizer.cpp
        Snapshot/SyntheticMusic.cpp)
target_link_libraries(VisualizerHeadless PUBLIC VisualizerScenes)
makeasound_library_settings(VisualizerHeadless)

add_executable(VisualizerSnapshot Snapshot/Main.cpp)
target_link_libraries(VisualizerSnapshot PRIVATE VisualizerHeadless)
set_makeasound_target_settings(VisualizerSnapshot)
