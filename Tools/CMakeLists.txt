set(CMAKE_FOLDER Tools)

if (TARGET MakeASoundValidator)
    add_subdirectory(Stressor)
endif ()

if (IOS)
    add_subdirectory(AUv3Probe)
endif ()
