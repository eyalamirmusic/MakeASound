set(CMAKE_FOLDER Lib/Convolution)

add_library(MakeASoundConvolution STATIC
        ChangeNotifier.cpp
        ConvolverPublisher.cpp
        CrossfadingConvolver.cpp
        ImpulseResponse.cpp
        IRPlayer.cpp)

add_library(MakeASound::Convolution ALIAS MakeASoundConvolution)

target_link_libraries(MakeASoundConvolution PUBLIC MakeASoundDSP MakeASoundFiles)
makeasound_library_settings(MakeASoundConvolution)
