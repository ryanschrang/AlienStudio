cmake_minimum_required(VERSION 3.24)
project(AlienMdaPlugins VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Build independently of the DAW, using the same JUCE version.
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
FetchContent_Declare(Mda
    GIT_REPOSITORY https://github.com/hollance/mda-plugins-juce.git
    GIT_TAG 552702479a9eac534f3abbf6e878a5eab473e0cb)
FetchContent_MakeAvailable(JUCE Mda)

set(mda_plugins Ambience Bandisto BeatBox Degrade Delay Detune Dither DX10
    Dynamics Envelope EPiano Image JX10 Limiter Loudness Overdrive Piano
    RezFilter RingMod Shepard Splitter Stereo SubSynth TestTone)
set(mda_instruments DX10 EPiano JX10 Piano)
set(ALIEN_MDA_PLUGINS "ALL" CACHE STRING "ALL or a semicolon-separated list of MDA plugins")
if(ALIEN_MDA_PLUGINS STREQUAL "ALL")
    set(selected_plugins ${mda_plugins})
else()
    set(selected_plugins ${ALIEN_MDA_PLUGINS})
endif()
foreach(plugin IN LISTS selected_plugins)
    if(NOT plugin IN_LIST mda_plugins)
        message(FATAL_ERROR "Unknown MDA plugin: ${plugin}")
    endif()
endforeach()

# Keep IDs stable even when only part of the library is selected.
add_custom_target(AlienMdaPlugins)
set(index 0)
foreach(plugin IN LISTS mda_plugins)
    math(EXPR index "${index} + 1")
    if(NOT plugin IN_LIST selected_plugins)
        continue()
    endif()
    if(index LESS 10)
        set(code "Md0${index}")
    else()
        set(code "Md${index}")
    endif()
    set(is_instrument FALSE)
    set(category Fx)
    if(plugin IN_LIST mda_instruments)
        set(is_instrument TRUE)
        set(category Instrument)
    endif()
    set(target "Mda${plugin}")
    juce_add_plugin(${target}
        COMPANY_NAME "MDA"
        PRODUCT_NAME "mda ${plugin}"
        BUNDLE_ID "org.alienstudio.mda.${plugin}"
        PLUGIN_MANUFACTURER_CODE Mdah
        PLUGIN_CODE ${code}
        FORMATS VST3
        IS_SYNTH ${is_instrument}
        NEEDS_MIDI_INPUT ${is_instrument}
        NEEDS_MIDI_OUTPUT FALSE
        VST3_CATEGORIES ${category}
        COPY_PLUGIN_AFTER_BUILD FALSE)
    juce_generate_juce_header(${target})
    target_sources(${target} PRIVATE "${mda_SOURCE_DIR}/${plugin}/Source/PluginProcessor.cpp")
    target_compile_definitions(${target} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0 _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(${target} PRIVATE juce::juce_audio_utils)
    get_target_property(bundle ${target}_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
    add_custom_target(${target}_package
        COMMAND ${CMAKE_COMMAND} -E make_directory "${bundle}/Contents/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${mda_SOURCE_DIR}/LICENSE.txt"
            "${bundle}/Contents/Resources/LICENSE-MDA.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${JUCE_SOURCE_DIR}/LICENSE.md"
            "${bundle}/Contents/Resources/LICENSE-JUCE.md"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
            "${bundle}/Contents/Resources/Build-MDA.cmake"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${bundle}"
            "${CMAKE_BINARY_DIR}/VST3/$<CONFIG>/mda ${plugin}.vst3"
        DEPENDS ${target}_VST3
        VERBATIM)
    add_dependencies(AlienMdaPlugins ${target}_package)
endforeach()
