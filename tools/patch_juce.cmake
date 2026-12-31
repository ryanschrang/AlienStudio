# One fix to JUCE's Windows audio (WASAPI) code, applied to the JUCE source the build compiles.
#
# When JUCE creates a shared or low-latency Windows Audio device it looks for the most channels the device takes by
# asking Windows about every channel count from 64 down, at every sample rate, in seven sample formats: about 6,500
# calls for each of the output and the input. A call can take tens of milliseconds, so choosing "Windows Audio" in the
# audio settings, or starting up with it saved, left the app "Not responding" for over a minute (measured: 79 s, and
# 7 s with this fix). In shared mode Windows mixes to the device's own channel layout, so the search is only needed
# in exclusive mode, where Windows answers at once.
#
# Included by CMakeLists.txt after JUCE is made available. Editing the file is safe to repeat: a source that already
# has the fix is left alone, and one where the line to change is missing (a JUCE upgrade) stops the configure.
# `cmake -DJUCE_DIR=<juce> -DCHECK=ON -P tools/patch_juce.cmake` only checks, and is the JuceWasapiPatch test.
if(NOT DEFINED JUCE_DIR)
    set(JUCE_DIR "${juce_SOURCE_DIR}")
endif()
set(alien_wasapi "${JUCE_DIR}/modules/juce_audio_devices/native/juce_WASAPI_windows.cpp")
set(alien_before "if (fallbackNumChannels >= maxNumChannelsToQuery)")
set(alien_after "if (! isExclusiveMode (deviceMode) || fallbackNumChannels >= maxNumChannelsToQuery)")

file(READ "${alien_wasapi}" alien_source)
string(FIND "${alien_source}" "${alien_after}" alien_patched)
if(alien_patched EQUAL -1)
    if(CHECK)
        message(FATAL_ERROR "JUCE's WASAPI channel search is not patched: ${alien_wasapi}")
    endif()
    string(FIND "${alien_source}" "${alien_before}" alien_found)
    if(alien_found EQUAL -1)
        message(FATAL_ERROR "tools/patch_juce.cmake: the line to change is not in ${alien_wasapi}. "
            "JUCE has changed: check queryMaxNumChannels and update or remove this patch.")
    endif()
    string(REPLACE "${alien_before}" "${alien_after}" alien_source "${alien_source}")
    file(WRITE "${alien_wasapi}" "${alien_source}")
    message(STATUS "Patched JUCE's WASAPI channel search in ${alien_wasapi}")
endif()
