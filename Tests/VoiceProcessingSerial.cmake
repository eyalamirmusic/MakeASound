# Read by ctest after NanoTest's discovered entries (TEST_INCLUDE_FILES), so the
# case names are in MakeASoundTests_TESTS.
#
# Opening a voice-processing unit on macOS reconfigures the devices it runs on,
# which another process's stream on the same output sees as the device changing
# under it: the allocation cases that measure a live device callback then count
# what that reroute allocates. So the cases that open one run on their own.
set(voice_processing_cases
        "^VoiceProcessing/deliversCallbacksFromTheUnit$"
        "^Allocations/theVoiceProcessingCallbackThreadStaysOffTheHeap$")

foreach (case IN LISTS MakeASoundTests_TESTS)
    foreach (pattern IN LISTS voice_processing_cases)
        if (case MATCHES "${pattern}")
            set_tests_properties("${case}" PROPERTIES RUN_SERIAL TRUE)
            break()
        endif ()
    endforeach ()
endforeach ()
