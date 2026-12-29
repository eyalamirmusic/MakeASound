# makeasound_add_plugin's ORIENTATION and DEVICE_FAMILY, checked in script mode
# (Resolve.cmake), so on every platform:
#
#   resolve          the defaults, each orientation and each family
#   badOrientation   an unknown ORIENTATION is an error
#   badDeviceFamily  an unknown DEVICE_FAMILY is an error
#   carriedAUv3      an AUv3 another plugin's app carries (AUV3_APP) installs on
#                    that app's families
#   carriedAUv3Shape and naming DEVICE_FAMILY there is an error
_makeasound_cmake_script_test(IOSShape/resolve resolve Resolve.cmake)
_makeasound_cmake_script_test(IOSShape/badOrientation badOrientation Resolve.cmake
        EXPECT_ERROR "portrait[ \n]+or[ \n]+landscape,[ \n]+not[ \n]+'sideways'")
_makeasound_cmake_script_test(IOSShape/badDeviceFamily badDeviceFamily Resolve.cmake
        EXPECT_ERROR "iphone[ \n]+and[ \n]+ipad,[ \n]+not[ \n]+'watch'")
_makeasound_cmake_script_test(IOSShape/carriedAUv3 carriedAUv3 Resolve.cmake)
_makeasound_cmake_script_test(IOSShape/carriedAUv3Shape carriedAUv3Shape Resolve.cmake
        EXPECT_ERROR "belong[ \n]+to[ \n]+the[ \n]+call[ \n]+that[ \n]+makes")
