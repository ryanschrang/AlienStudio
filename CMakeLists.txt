cmake_minimum_required(VERSION 3.24)
# Major and minor only: the last number is the build number, which cmake/AlienVersion.cmake adds at build time.
project(AlienStudio VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)
# Session capacity profile (T1-04, src/SessionCapacity.h). Release defaults are 512 tracks and 128 scenes.
set(ALIEN_SESSION_TRACKS 512 CACHE STRING "Compiled Session track capacity (16-1024; default 512)")
set(ALIEN_SESSION_SCENES 128 CACHE STRING "Compiled Session scene capacity (32-256; default 128)")
add_compile_definitions(ALIEN_MAX_SESSION_TRACKS=${ALIEN_SESSION_TRACKS} ALIEN_MAX_SESSION_SCENES=${ALIEN_SESSION_SCENES})
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
include(tools/patch_juce.cmake)   # WASAPI shared mode: no 64-channel search when a device opens
# CLAP (MIT, header-only): the C headers the CLAP host and the test CLAP plugin are written against (PARITY-38).
FetchContent_Declare(Clap GIT_REPOSITORY https://github.com/free-audio/clap.git GIT_TAG 1.2.7 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(Clap)
# ARA 2 (Apache-2.0, PARITY-38): JUCE's host classes for VST3 and AU are compiled against the SDK's API and Library
# (docs/ARA2_HOST_DESIGN.md). ARA_Examples holds the SDK's test plug-in, built for the tests further down.
option(ALIEN_PLUGINHOST_ARA "Host ARA 2 plug-ins (fetches the Apache-2.0 ARA SDK)" ON)
if(ALIEN_PLUGINHOST_ARA AND (WIN32 OR APPLE))
    FetchContent_Declare(AraSdk GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git GIT_TAG releases/2.3.0 GIT_SHALLOW TRUE
        GIT_SUBMODULES ARA_API ARA_Library ARA_Examples)
    FetchContent_MakeAvailable(AraSdk)
    juce_set_ara_sdk_path("${arasdk_SOURCE_DIR}")
    include_directories(SYSTEM "${arasdk_SOURCE_DIR}")
endif()
# Ableton Link is header-only. Populate the pinned source without enabling its
# example targets (which can download the Steinberg ASIO SDK on Windows).
FetchContent_Declare(AbletonLink GIT_REPOSITORY https://github.com/Ableton/link.git
    GIT_TAG Link-4.1.1 GIT_SHALLOW TRUE GIT_SUBMODULES_RECURSE TRUE)
FetchContent_GetProperties(AbletonLink)
if(NOT abletonlink_POPULATED)
    FetchContent_Populate(AbletonLink)
endif()
include(${abletonlink_SOURCE_DIR}/cmake_include/ConfigureAbletonLink.cmake)
ConfigureAbletonLink(${abletonlink_SOURCE_DIR})
if(WIN32)
    # JUCE/platform headers may otherwise pull legacy WinSock.h in before
    # Link's standalone Asio includes winsock2.h.
    set_property(TARGET Ableton::Link APPEND PROPERTY
        INTERFACE_COMPILE_DEFINITIONS WIN32_LEAN_AND_MEAN)
endif()
# MIDI-10: optional Windows MIDI Services App SDK for UMP endpoint open.
# Default OFF keeps CI dependency-free; enable with a local NuGet/vcpkg install of
# microsoft-windows-devices-midi2 (defines ALIEN_HAVE_WINDOWS_MIDI_SERVICES).
option(ALIEN_WINDOWS_MIDI_SERVICES "Link Windows MIDI Services App SDK for UMP endpoint open" OFF)
set(ALIEN_WINDOWS_MIDI_SERVICES_TARGET "")
if(WIN32 AND ALIEN_WINDOWS_MIDI_SERVICES)
    find_package(microsoft-windows-devices-midi2 CONFIG REQUIRED)
    set(ALIEN_WINDOWS_MIDI_SERVICES_TARGET Microsoft::Windows::Devices::Midi2)
endif()
# PARITY-35: stem separation runs a downloaded model (never shipped, fetched by the app when the user asks) in ONNX
# Runtime with DirectML. On for x64 Windows builds: configuring fetches Microsoft's pinned NuGet package, and its
# DLLs go beside AlienStudio.exe. DirectML itself is the copy that comes with Windows. See THIRD_PARTY_NOTICES.md.
set(ALIEN_STEMS_DEFAULT OFF)
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64")
    set(ALIEN_STEMS_DEFAULT ON)
endif()
option(ALIEN_ENABLE_ONNX_STEM_SEPARATION "Stem separation with ONNX Runtime and DirectML (x64 Windows)" ${ALIEN_STEMS_DEFAULT})
set(ALIEN_STEM_RUNTIME_DLLS "")
if(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
    include(FetchContent)
    FetchContent_Declare(alien_onnxruntime
        URL https://www.nuget.org/api/v2/package/Microsoft.ML.OnnxRuntime.DirectML/1.24.4
        URL_HASH SHA512=6633b2bf8f79be17d55e84c9a76bad4729fc8abd53148bc28f407d24ff106460574b4a05c7e958ed9099a927675528505fa12dc588b64f754eb585dc9814d5e0
        DOWNLOAD_NAME onnxruntime-directml.zip)
    FetchContent_MakeAvailable(alien_onnxruntime)
    set(ALIEN_ORT_NATIVE "${alien_onnxruntime_SOURCE_DIR}/runtimes/win-x64/native")
    add_library(AlienOnnxRuntime SHARED IMPORTED)
    set_target_properties(AlienOnnxRuntime PROPERTIES
        IMPORTED_LOCATION "${ALIEN_ORT_NATIVE}/onnxruntime.dll"
        IMPORTED_IMPLIB "${ALIEN_ORT_NATIVE}/onnxruntime.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${alien_onnxruntime_SOURCE_DIR}/build/native/include")
    set(ALIEN_STEM_RUNTIME_DLLS
        "${ALIEN_ORT_NATIVE}/onnxruntime.dll"
        "${ALIEN_ORT_NATIVE}/onnxruntime_providers_shared.dll")
endif()
# The Command Engine's compiled code. Command's copy, move, destructor and converting constructor are in files of their own (see Command in
# CommandEngine.h): together they are the largest compile in the project, so they are compiled once and split up.
set(ALIEN_COMMAND_SOURCES src/CommandEngine.cpp src/CommandDescribe.cpp src/CommandRefusal.cpp src/CommandApply.cpp src/CommandEdits.cpp
    src/CommandWorkflows.cpp src/CommandLifetime.cpp src/CommandCopyAssign.cpp src/CommandMoveAssign.cpp
    src/CommandConvert1.cpp src/CommandConvert2.cpp src/CommandConvert3.cpp)
juce_add_gui_app(AlienStudio PRODUCT_NAME "Alien Studio" COMPANY_NAME "Alien Studio" BUNDLE_ID "org.alienstudio.daw"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Alien Studio uses audio input to record and monitor tracks.")
# The version every program shows and is stamped with: 1.0.<build number>. JUCE's own version properties stay at
# PROJECT_VERSION, because they reach JuceHeader.h and a change there recompiles everything.
set(ALIEN_VERSION_DIR "${CMAKE_BINARY_DIR}/version")
set(ALIEN_VERSION_STAMP ${CMAKE_COMMAND} "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
    "-DOUTPUT=${ALIEN_VERSION_DIR}/AlienVersion.h" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/AlienVersion.cmake")
execute_process(COMMAND ${ALIEN_VERSION_STAMP} COMMAND_ERROR_IS_FATAL ANY)
add_custom_target(AlienVersionStamp COMMAND ${ALIEN_VERSION_STAMP}
    BYPRODUCTS "${ALIEN_VERSION_DIR}/AlienVersion.h" VERBATIM)
add_library(AlienBuildInfo STATIC src/BuildInfo.cpp)
target_include_directories(AlienBuildInfo PRIVATE "${ALIEN_VERSION_DIR}" PUBLIC src)
add_dependencies(AlienBuildInfo AlienVersionStamp)
# Windows file properties. JUCE programs include the file from JUCE's own .rc; a plain library compiles it.
function(alien_stamp_version target description)
    if(NOT WIN32)
        return()
    endif()
    set(ALIEN_FILE_DESCRIPTION "${description}")
    set(rc "${ALIEN_VERSION_DIR}/${target}Version.rc")
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/resources/AlienVersion.rc.in" "${rc}" @ONLY)
    target_include_directories(${target} PRIVATE "${ALIEN_VERSION_DIR}")
    if(TARGET ${target}_rc_lib)
        target_compile_definitions(${target} PRIVATE "JUCE_USER_DEFINED_RC_FILE=\"${rc}\"")
        add_dependencies(${target}_rc_lib AlienVersionStamp)
    else()
        enable_language(RC)
        target_sources(${target} PRIVATE "${rc}")
        add_dependencies(${target} AlienVersionStamp)
    endif()
endfunction()
set(ALIEN_SCRIPT_SOURCES src/CommandScript.cpp src/UserScript.cpp src/ScriptHost.cpp)
target_sources(AlienStudio PRIVATE ${ALIEN_SCRIPT_SOURCES} src/Main.cpp src/VideoMedia.cpp src/ProjectController.cpp src/ToneEngine.cpp src/RackEngine.cpp src/SessionProject.cpp src/AssistantKeyStore.cpp ${ALIEN_COMMAND_SOURCES})
# A4 / PARITY-38: VST3 on every platform; Audio Units via JUCE on Apple; CLAP effects through src/ClapHost.h. ARA 2: docs/ARA2_HOST_DESIGN.md.
set(ALIEN_PLUGIN_HOST_DEFINES JUCE_PLUGINHOST_VST3=1 ALIEN_PLUGINHOST_CLAP=1)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND ALIEN_PLUGIN_HOST_DEFINES JUCE_JACK=1)
endif()
if(APPLE)
    list(APPEND ALIEN_PLUGIN_HOST_DEFINES JUCE_PLUGINHOST_AU=1)
endif()
if(ALIEN_PLUGINHOST_ARA AND (WIN32 OR APPLE))
    list(APPEND ALIEN_PLUGIN_HOST_DEFINES JUCE_PLUGINHOST_ARA=1)
endif()
# ASIO (T1-04 D42): the SDK headers inside JUCE, used under Steinberg's GPLv3 option. See THIRD_PARTY_NOTICES.md.
if(WIN32)
    list(APPEND ALIEN_PLUGIN_HOST_DEFINES JUCE_ASIO=1)
endif()
target_compile_definitions(AlienStudio PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ${ALIEN_PLUGIN_HOST_DEFINES})
if(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
    target_sources(AlienStudio PRIVATE src/OnnxStemExport.cpp)
    target_compile_definitions(AlienStudio PRIVATE ALIEN_ENABLE_ONNX_STEM_SEPARATION=1)
    target_link_libraries(AlienStudio PRIVATE AlienOnnxRuntime)
    add_custom_command(TARGET AlienStudio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ALIEN_STEM_RUNTIME_DLLS} $<TARGET_FILE_DIR:AlienStudio>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${alien_onnxruntime_SOURCE_DIR}/LICENSE" "$<TARGET_FILE_DIR:AlienStudio>/ONNXRuntime-LICENSE.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${alien_onnxruntime_SOURCE_DIR}/ThirdPartyNotices.txt" "$<TARGET_FILE_DIR:AlienStudio>/ONNXRuntime-ThirdPartyNotices.txt"
        VERBATIM)
endif()
# Branding artwork embedded for the splash screen and in-app logo (the Windows
# executable icon is embedded separately from the ICO below).
juce_add_binary_data(AlienStudioBranding HEADER_NAME BrandingData.h NAMESPACE BrandingData
    SOURCES assets/branding/AlienStudio_Icon_Corrected.png
        # Steinberg's trademark artwork, unaltered (T1-04 D42); not under the GPL.
        assets/branding/ASIO-compatible-logo-Steinberg-TM-BW.png)
target_link_libraries(AlienStudio PRIVATE clap AlienBuildInfo AlienStudioBranding Ableton::Link juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra juce::juce_osc juce::juce_dsp juce::juce_cryptography)
juce_generate_juce_header(AlienStudio)
alien_stamp_version(AlienStudio "Alien Studio")
if(APPLE)
    add_custom_command(TARGET AlienStudio POST_BUILD
        COMMAND ${ALIEN_VERSION_STAMP} "-DPLIST=$<TARGET_BUNDLE_CONTENT_DIR:AlienStudio>/Info.plist"
        VERBATIM)
endif()
# 8 MB of stack for every thread (Windows gives 1 MB): the Piano Roll tools keep note selections on the stack,
# and at 4,096 notes a clip (LIVE-04) one Debug frame is 660 KB and calls another of 340 KB.
if(MSVC)
    target_link_options(AlienStudio PRIVATE /STACK:8388608)
endif()
# The Starter Pack (drum samples and MIDI clips, see THIRD_PARTY_NOTICES.md) goes next to the
# executable, where the app looks for it.
set(ALIEN_STARTER_PACK "${CMAKE_CURRENT_SOURCE_DIR}/content/Starter Pack")
set(ALIEN_DATA_DIR "$<TARGET_FILE_DIR:AlienStudio>")
if(APPLE)
    set(ALIEN_DATA_DIR "$<TARGET_BUNDLE_CONTENT_DIR:AlienStudio>/Resources")
endif()
add_custom_command(TARGET AlienStudio POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${ALIEN_STARTER_PACK}" "${ALIEN_DATA_DIR}/Starter Pack"
    VERBATIM)

# Help > User manual and Help > What's New open these PDFs from a Documentation folder next to the executable
# (src/HelpDocuments.h holds the same names). The installer and the Release artifact ship that folder. A PDF
# not in the checkout is skipped, and the app then opens the copy on GitHub instead.
set(ALIEN_HELP_DOCUMENTS
    "Alien_Studio_User_Manual.pdf=Alien Studio User Manual.pdf"
    "Alien_Studio_README.pdf=What's New in Alien Studio.pdf")
foreach(entry IN LISTS ALIEN_HELP_DOCUMENTS)
    string(FIND "${entry}" "=" split)
    string(SUBSTRING "${entry}" 0 ${split} source_name)
    math(EXPR after "${split} + 1")
    string(SUBSTRING "${entry}" ${after} -1 installed_name)
    set(source_file "${CMAKE_CURRENT_SOURCE_DIR}/docs/${source_name}")
    if(EXISTS "${source_file}")
        add_custom_command(TARGET AlienStudio POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${ALIEN_DATA_DIR}/Documentation"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${source_file}" "${ALIEN_DATA_DIR}/Documentation/${installed_name}"
            VERBATIM)
    else()
        message(STATUS "Help document docs/${source_name} not found; Help will open it on GitHub")
    endif()
endforeach()
# Reconfigure when a file is added to docs/, so a PDF that arrives with a pull is picked up by the next build.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/docs")

# AlienPluginCheck: a command-line tool that scans for VST3 plugins and tests whether Alien Studio can
# host them, each in its own process. Built with the app so it can be run on a machine with real plugins.
juce_add_console_app(AlienPluginCheck PRODUCT_NAME "AlienPluginCheck" COMPANY_NAME "Alien Studio")
target_sources(AlienPluginCheck PRIVATE src/PluginCheckMain.cpp)
target_include_directories(AlienPluginCheck PRIVATE src)
target_compile_definitions(AlienPluginCheck PRIVATE JUCE_APPLICATION_NAME_STRING="AlienPluginCheck" JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
alien_stamp_version(AlienPluginCheck "AlienPluginCheck")
target_link_libraries(AlienPluginCheck PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

# AlienPluginWorker: out-of-process VST3 effect host (B7 / roadmap 8.2 part 2). The DAW starts one
# worker per sandboxed plugin; audio and control frames use src/SandboxTransport.h.
juce_add_console_app(AlienPluginWorker PRODUCT_NAME "AlienPluginWorker" COMPANY_NAME "Alien Studio")
target_sources(AlienPluginWorker PRIVATE src/SandboxPluginWorkerMain.cpp)
target_include_directories(AlienPluginWorker PRIVATE src)
target_compile_definitions(AlienPluginWorker PRIVATE JUCE_APPLICATION_NAME_STRING="AlienPluginWorker" JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
alien_stamp_version(AlienPluginWorker "AlienPluginWorker")
target_link_libraries(AlienPluginWorker PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

# AlienDeviceTiming: times the shared playback callback on a real audio device, one capacity workload at
# a time (T1-04 D31, docs/DEVICE_TIMING.md). Built with the app so it can be run on the machine being measured.
juce_add_console_app(AlienDeviceTiming PRODUCT_NAME "AlienDeviceTiming" COMPANY_NAME "Alien Studio")
target_sources(AlienDeviceTiming PRIVATE src/DeviceTimingMain.cpp src/ToneEngine.cpp src/RackEngine.cpp src/SessionProject.cpp)
target_include_directories(AlienDeviceTiming PRIVATE src)
target_compile_definitions(AlienDeviceTiming PRIVATE JUCE_APPLICATION_NAME_STRING="AlienDeviceTiming" JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
alien_stamp_version(AlienDeviceTiming "AlienDeviceTiming")
target_link_libraries(AlienDeviceTiming PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

# AlienDJ: the optional DJ module (DJ-01), shipped by its own Setup beside the app. No JUCE: the app loads it
# through the plain C interface in src/DjModuleAbi.h (src/DjModuleLoader.h). Its output goes to
# <build>/dj/<config> so the main installer, which packages *.exe from the app folder, never picks it up.
add_library(AlienDJ SHARED src/dj/DjModule.cpp)
target_compile_features(AlienDJ PRIVATE cxx_std_20)
alien_stamp_version(AlienDJ "Alien Studio DJ module")
set_target_properties(AlienDJ PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dj"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/dj/Debug"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/dj/Release")

# The Release app-check group builds both command-line tools. They use the same JUCE
# modules and plugin-host settings, so compile those modules once and share them.
add_library(AlienHostToolsJuceShared STATIC)
target_link_libraries(AlienHostToolsJuceShared PRIVATE
    juce::juce_audio_basics juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_processors
    juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra)
target_compile_definitions(AlienHostToolsJuceShared
    PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 ${ALIEN_PLUGIN_HOST_DEFINES}
    INTERFACE $<TARGET_PROPERTY:AlienHostToolsJuceShared,COMPILE_DEFINITIONS>)
target_include_directories(AlienHostToolsJuceShared INTERFACE $<TARGET_PROPERTY:AlienHostToolsJuceShared,INCLUDE_DIRECTORIES>)
target_compile_options(AlienHostToolsJuceShared INTERFACE $<TARGET_PROPERTY:AlienHostToolsJuceShared,COMPILE_OPTIONS>)
target_link_libraries(AlienHostToolsJuceShared PUBLIC clap)
target_link_libraries(AlienHostToolsJuceShared INTERFACE Threads::Threads ${CMAKE_DL_LIBS})
target_link_libraries(AlienPluginCheck PRIVATE AlienHostToolsJuceShared AlienBuildInfo)
target_link_libraries(AlienPluginWorker PRIVATE AlienHostToolsJuceShared)
target_link_libraries(AlienDeviceTiming PRIVATE AlienHostToolsJuceShared Ableton::Link)

# Keep the sandbox worker next to the app so SandboxedPlugin can find it by sibling path.
add_custom_command(TARGET AlienStudio POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:AlienPluginWorker>"
        "$<TARGET_FILE_DIR:AlienStudio>/$<TARGET_FILE_NAME:AlienPluginWorker>"
    COMMENT "Copy AlienPluginWorker beside AlienStudio"
    VERBATIM)
add_dependencies(AlienStudio AlienPluginWorker)

if(WIN32)
    enable_language(RC)
    set(ALIEN_STUDIO_WINDOWS_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/branding/AlienStudio_Icon_Corrected.ico")
    configure_file(resources/AlienStudioIcons.rc.in
        "${CMAKE_CURRENT_BINARY_DIR}/AlienStudioIcons.rc" @ONLY)
    # Keep JUCE's generated VERSIONINFO, and compile the supplied ICO unchanged.
    target_sources(AlienStudio PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/AlienStudioIcons.rc")
    set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/AlienStudioIcons.rc" APPEND
        PROPERTY OBJECT_DEPENDS "${ALIEN_STUDIO_WINDOWS_ICON}")
    # MIDI-10: WindowsUmpInputBackend probes Windows MIDI Services via COM.
    target_link_libraries(AlienStudio PRIVATE ole32)
    if(ALIEN_WINDOWS_MIDI_SERVICES_TARGET)
        target_compile_definitions(AlienStudio PRIVATE ALIEN_HAVE_WINDOWS_MIDI_SERVICES=1)
        target_link_libraries(AlienStudio PRIVATE ${ALIEN_WINDOWS_MIDI_SERVICES_TARGET})
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME JuceWasapiPatch COMMAND ${CMAKE_COMMAND} "-DJUCE_DIR=${juce_SOURCE_DIR}" -DCHECK=ON
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_juce.cmake")

    add_executable(DrumSamplerTests tests/DrumSamplerTests.cpp)
    target_include_directories(DrumSamplerTests PRIVATE src)
    add_test(NAME DrumSamplerTests COMMAND DrumSamplerTests)

    add_executable(ChordSuggestTests tests/ChordSuggestTests.cpp)
    target_include_directories(ChordSuggestTests PRIVATE src)
    add_test(NAME ChordSuggestTests COMMAND ChordSuggestTests)

    add_executable(ChordIdeasTests tests/ChordIdeasTests.cpp)
    target_include_directories(ChordIdeasTests PRIVATE src)
    add_test(NAME ChordIdeasTests COMMAND ChordIdeasTests)
    add_executable(ChordFollowTests tests/ChordFollowTests.cpp)
    target_include_directories(ChordFollowTests PRIVATE src)
    add_test(NAME ChordFollowTests COMMAND ChordFollowTests)

    add_executable(TimecodeTests tests/TimecodeTests.cpp)
    target_include_directories(TimecodeTests PRIVATE src)
    add_test(NAME TimecodeTests COMMAND TimecodeTests)

    add_executable(VideoDecoderTests tests/VideoDecoderTests.cpp)
    target_include_directories(VideoDecoderTests PRIVATE src)
    target_link_libraries(VideoDecoderTests PRIVATE Threads::Threads)
    add_test(NAME VideoDecoderTests COMMAND VideoDecoderTests)

    if(WIN32)
        add_executable(VideoMediaTests tests/VideoMediaTests.cpp src/VideoMedia.cpp)
        target_include_directories(VideoMediaTests PRIVATE src)
        add_test(NAME VideoMediaTests COMMAND VideoMediaTests)
        set_tests_properties(VideoMediaTests PROPERTIES SKIP_RETURN_CODE 77)
    endif()

    add_executable(SynthEngineTests tests/SynthEngineTests.cpp)
    target_include_directories(SynthEngineTests PRIVATE src)
    add_test(NAME SynthEngineTests COMMAND SynthEngineTests)

    add_executable(RecordingQueueTests tests/RecordingQueueTests.cpp)
    target_include_directories(RecordingQueueTests PRIVATE src)
    target_link_libraries(RecordingQueueTests PRIVATE Threads::Threads)
    add_test(NAME RecordingQueueTests COMMAND RecordingQueueTests)
    add_executable(ExternalSyncTests tests/ExternalSyncTests.cpp)
    target_include_directories(ExternalSyncTests PRIVATE src)
    target_link_libraries(ExternalSyncTests PRIVATE Threads::Threads)
    add_test(NAME ExternalSyncTests COMMAND ExternalSyncTests)
    add_executable(MidiClockSyncTests tests/MidiClockSyncTests.cpp)
    target_include_directories(MidiClockSyncTests PRIVATE src)
    add_test(NAME MidiClockSyncTests COMMAND MidiClockSyncTests)
    add_executable(TapTempoTests tests/TapTempoTests.cpp)
    target_include_directories(TapTempoTests PRIVATE src)
    add_test(NAME TapTempoTests COMMAND TapTempoTests)
    add_executable(ViewRegistryTests tests/ViewRegistryTests.cpp)
    target_include_directories(ViewRegistryTests PRIVATE src)
    add_test(NAME ViewRegistryTests COMMAND ViewRegistryTests)

    set_tests_properties(RecordingQueueTests PROPERTIES TIMEOUT 30)
    add_executable(MidiInputTests tests/MidiInputTests.cpp)
    target_include_directories(MidiInputTests PRIVATE src)
    target_link_libraries(MidiInputTests PRIVATE Threads::Threads)
    add_test(NAME MidiInputTests COMMAND MidiInputTests)
    add_executable(Midi2UmpTests tests/Midi2UmpTests.cpp)
    target_include_directories(Midi2UmpTests PRIVATE src)
    target_link_libraries(Midi2UmpTests PRIVATE Threads::Threads)
    add_test(NAME Midi2UmpTests COMMAND Midi2UmpTests)
    add_executable(Midi2UmpInputTests tests/Midi2UmpInputTests.cpp)
    target_include_directories(Midi2UmpInputTests PRIVATE src)
    target_link_libraries(Midi2UmpInputTests PRIVATE Threads::Threads)
    if(WIN32)
        target_link_libraries(Midi2UmpInputTests PRIVATE ole32)
        if(ALIEN_WINDOWS_MIDI_SERVICES_TARGET)
            target_compile_definitions(Midi2UmpInputTests PRIVATE ALIEN_HAVE_WINDOWS_MIDI_SERVICES=1)
            target_link_libraries(Midi2UmpInputTests PRIVATE ${ALIEN_WINDOWS_MIDI_SERVICES_TARGET})
        endif()
    endif()
    add_test(NAME Midi2UmpInputTests COMMAND Midi2UmpInputTests)
    add_executable(Midi2UmpOutputTests tests/Midi2UmpOutputTests.cpp)
    target_include_directories(Midi2UmpOutputTests PRIVATE src)
    target_link_libraries(Midi2UmpOutputTests PRIVATE Threads::Threads)
    if(WIN32)
        target_link_libraries(Midi2UmpOutputTests PRIVATE ole32)
    endif()
    add_test(NAME Midi2UmpOutputTests COMMAND Midi2UmpOutputTests)
    add_executable(MidiOutputTests tests/MidiOutputTests.cpp)
    target_include_directories(MidiOutputTests PRIVATE src)
    add_test(NAME MidiOutputTests COMMAND MidiOutputTests)
    add_executable(MidiControllerMappingsTests tests/MidiControllerMappingsTests.cpp)
    target_include_directories(MidiControllerMappingsTests PRIVATE src)
    add_test(NAME MidiControllerMappingsTests COMMAND MidiControllerMappingsTests)
    add_executable(PluginMidiLearnTests tests/PluginMidiLearnTests.cpp)
    target_include_directories(PluginMidiLearnTests PRIVATE src)
    target_link_libraries(PluginMidiLearnTests PRIVATE Threads::Threads)
    add_test(NAME PluginMidiLearnTests COMMAND PluginMidiLearnTests)
    add_executable(HoverMidiMapTests tests/HoverMidiMapTests.cpp)
    target_include_directories(HoverMidiMapTests PRIVATE src)
    target_link_libraries(HoverMidiMapTests PRIVATE Threads::Threads)
    add_test(NAME HoverMidiMapTests COMMAND HoverMidiMapTests)
    add_executable(MidiControllerProfileTests tests/MidiControllerProfileTests.cpp)
    target_include_directories(MidiControllerProfileTests PRIVATE src)
    add_test(NAME MidiControllerProfileTests COMMAND MidiControllerProfileTests)
    add_executable(TrackFoldersTests tests/TrackFoldersTests.cpp)
    target_include_directories(TrackFoldersTests PRIVATE src)
    add_test(NAME TrackFoldersTests COMMAND TrackFoldersTests)
    add_executable(SessionAudioClipTests tests/SessionAudioClipTests.cpp)
    target_include_directories(SessionAudioClipTests PRIVATE src)
    add_test(NAME SessionAudioClipTests COMMAND SessionAudioClipTests)
    add_executable(SampleRateConversionTests tests/SampleRateConversionTests.cpp)
    target_include_directories(SampleRateConversionTests PRIVATE src)
    target_link_libraries(SampleRateConversionTests PRIVATE Threads::Threads)
    add_test(NAME SampleRateConversionTests COMMAND SampleRateConversionTests)
    add_executable(ClipEditTests tests/ClipEditTests.cpp)
    target_include_directories(ClipEditTests PRIVATE src)
    target_compile_definitions(ClipEditTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(ClipEditTests PRIVATE juce::juce_dsp)
    add_test(NAME ClipEditTests COMMAND ClipEditTests)
    add_executable(SpectralEditTests tests/SpectralEditTests.cpp)
    target_include_directories(SpectralEditTests PRIVATE src)
    target_compile_definitions(SpectralEditTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(SpectralEditTests PRIVATE juce::juce_dsp)
    add_test(NAME SpectralEditTests COMMAND SpectralEditTests)
    add_executable(AssistantTests tests/AssistantTests.cpp)
    target_include_directories(AssistantTests PRIVATE src)
    target_compile_definitions(AssistantTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(AssistantTests PRIVATE juce::juce_core)
    add_test(NAME AssistantTests COMMAND AssistantTests)
    add_executable(SessionProjectTests tests/SessionProjectTests.cpp)
    target_include_directories(SessionProjectTests PRIVATE src)
    target_compile_definitions(SessionProjectTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(SessionProjectTests PRIVATE juce::juce_core)
    add_test(NAME SessionProjectTests COMMAND SessionProjectTests)
    add_executable(ForeignProjectTests tests/ForeignProjectTests.cpp)
    target_include_directories(ForeignProjectTests PRIVATE src)
    target_compile_definitions(ForeignProjectTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(ForeignProjectTests PRIVATE juce::juce_core)
    add_test(NAME ForeignProjectTests COMMAND ForeignProjectTests)
    # QA: damaged and truncated files into the loaders. The seeds are the repository's own example projects, MIDI and FLP files.
    add_executable(QaDamagedInputTests tests/QaDamagedInputTests.cpp)
    target_include_directories(QaDamagedInputTests PRIVATE src)
    target_compile_definitions(QaDamagedInputTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(QaDamagedInputTests PRIVATE juce::juce_audio_formats juce::juce_audio_processors)
    add_test(NAME QaDamagedInputTests COMMAND QaDamagedInputTests 100 "${CMAKE_BINARY_DIR}/qa-damaged-input"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/flp"
        "${ALIEN_STARTER_PACK}/MIDI" "${ALIEN_STARTER_PACK}/Drums")
    set_tests_properties(QaDamagedInputTests PROPERTIES TIMEOUT 900)
    add_executable(DawProjectTests tests/DawProjectTests.cpp)
    target_include_directories(DawProjectTests PRIVATE src)
    target_compile_definitions(DawProjectTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(DawProjectTests PRIVATE juce::juce_core)
    add_test(NAME DawProjectTests COMMAND DawProjectTests)
    add_executable(DawProjectExportTests tests/DawProjectExportTests.cpp)
    target_include_directories(DawProjectExportTests PRIVATE src)
    target_compile_definitions(DawProjectExportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(DawProjectExportTests PRIVATE juce::juce_core)
    add_test(NAME DawProjectExportTests COMMAND DawProjectExportTests)
    add_executable(AbletonImportTests tests/AbletonImportTests.cpp)
    target_include_directories(AbletonImportTests PRIVATE src)
    target_compile_definitions(AbletonImportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(AbletonImportTests PRIVATE juce::juce_core)
    add_test(NAME AbletonImportTests COMMAND AbletonImportTests)
    add_executable(AbletonExportTests tests/AbletonExportTests.cpp)
    target_include_directories(AbletonExportTests PRIVATE src)
    target_compile_definitions(AbletonExportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(AbletonExportTests PRIVATE juce::juce_core)
    add_test(NAME AbletonExportTests COMMAND AbletonExportTests)
    add_executable(FlStudioExportTests tests/FlStudioExportTests.cpp)
    target_include_directories(FlStudioExportTests PRIVATE src)
    target_compile_definitions(FlStudioExportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(FlStudioExportTests PRIVATE juce::juce_core)
    add_test(NAME FlStudioExportTests COMMAND FlStudioExportTests)
    add_executable(FlStudioImportTests tests/FlStudioImportTests.cpp)
    target_include_directories(FlStudioImportTests PRIVATE src)
    target_compile_definitions(FlStudioImportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
        ALIEN_FLP_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/flp")
    target_link_libraries(FlStudioImportTests PRIVATE juce::juce_core)
    add_test(NAME FlStudioImportTests COMMAND FlStudioImportTests)
    add_executable(AudioClipImportTests tests/AudioClipImportTests.cpp)
    target_include_directories(AudioClipImportTests PRIVATE src tests)
    target_compile_definitions(AudioClipImportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(AudioClipImportTests PRIVATE juce::juce_audio_formats)
    add_test(NAME AudioClipImportTests COMMAND AudioClipImportTests)
    add_executable(RexImportTests tests/RexImportTests.cpp)
    target_include_directories(RexImportTests PRIVATE src)
    target_compile_definitions(RexImportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(RexImportTests PRIVATE juce::juce_audio_formats)
    add_test(NAME RexImportTests COMMAND RexImportTests)
    add_executable(PianoRollSequenceTests tests/PianoRollSequenceTests.cpp)
    target_include_directories(PianoRollSequenceTests PRIVATE src)
    target_link_libraries(PianoRollSequenceTests PRIVATE Threads::Threads)
    # Some fixtures put two prepared schedulers on the stack.
    target_link_options(PianoRollSequenceTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:4194304>")
    add_test(NAME PianoRollSequenceTests COMMAND PianoRollSequenceTests)
    add_executable(PianoRollProcessingTests tests/PianoRollProcessingTests.cpp)
    target_include_directories(PianoRollProcessingTests PRIVATE src)
    target_link_options(PianoRollProcessingTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:4194304>")
    add_test(NAME PianoRollProcessingTests COMMAND PianoRollProcessingTests)
    add_executable(PianoRollTransposeTests tests/PianoRollTransposeTests.cpp)
    target_include_directories(PianoRollTransposeTests PRIVATE src)
    target_compile_definitions(PianoRollTransposeTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(PianoRollTransposeTests PRIVATE juce::juce_gui_basics)
    add_test(NAME PianoRollTransposeTests COMMAND PianoRollTransposeTests)
    add_executable(PianoRollSplitTests tests/PianoRollSplitTests.cpp)
    target_include_directories(PianoRollSplitTests PRIVATE src)
    target_compile_definitions(PianoRollSplitTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(PianoRollSplitTests PRIVATE juce::juce_gui_basics)
    add_test(NAME PianoRollSplitTests COMMAND PianoRollSplitTests)
    add_executable(PianoRollGhostNotesTests tests/PianoRollGhostNotesTests.cpp)
    target_include_directories(PianoRollGhostNotesTests PRIVATE src)
    target_compile_definitions(PianoRollGhostNotesTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PianoRollGhostNotesTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PianoRollGhostNotesTests COMMAND PianoRollGhostNotesTests)
    add_executable(PianoRollMultiClipTests tests/PianoRollMultiClipTests.cpp)
    target_include_directories(PianoRollMultiClipTests PRIVATE src)
    target_compile_definitions(PianoRollMultiClipTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PianoRollMultiClipTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PianoRollMultiClipTests COMMAND PianoRollMultiClipTests)
    add_executable(PianoRollClipboardTests tests/PianoRollClipboardTests.cpp)
    target_include_directories(PianoRollClipboardTests PRIVATE src)
    add_test(NAME PianoRollClipboardTests COMMAND PianoRollClipboardTests)
    add_executable(PianoRollProgressionTests tests/PianoRollProgressionTests.cpp)
    target_include_directories(PianoRollProgressionTests PRIVATE src)
    add_test(NAME PianoRollProgressionTests COMMAND PianoRollProgressionTests)
    add_executable(PianoRollChordStampTests tests/PianoRollChordStampTests.cpp)
    target_include_directories(PianoRollChordStampTests PRIVATE src)
    add_test(NAME PianoRollChordStampTests COMMAND PianoRollChordStampTests)
    add_executable(PianoRollScaleTests tests/PianoRollScaleTests.cpp)
    target_include_directories(PianoRollScaleTests PRIVATE src)
    add_test(NAME PianoRollScaleTests COMMAND PianoRollScaleTests)
    add_executable(MidiFxTests tests/MidiFxTests.cpp)
    target_include_directories(MidiFxTests PRIVATE src)
    add_test(NAME MidiFxTests COMMAND MidiFxTests)
    add_executable(LiveChordsTests tests/LiveChordsTests.cpp)
    target_include_directories(LiveChordsTests PRIVATE src)
    add_test(NAME LiveChordsTests COMMAND LiveChordsTests)
    add_executable(PianoRollHarmonizeTests tests/PianoRollHarmonizeTests.cpp)
    target_include_directories(PianoRollHarmonizeTests PRIVATE src)
    add_test(NAME PianoRollHarmonizeTests COMMAND PianoRollHarmonizeTests)
    add_executable(ChordNameTests tests/ChordNameTests.cpp)
    target_include_directories(ChordNameTests PRIVATE src)
    add_test(NAME ChordNameTests COMMAND ChordNameTests)
    add_executable(ChordPadsPanelTests tests/ChordPadsPanelTests.cpp)
    target_include_directories(ChordPadsPanelTests PRIVATE src)
    target_compile_definitions(ChordPadsPanelTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ChordPadsPanelTests PRIVATE juce::juce_gui_basics juce::juce_events juce::juce_graphics juce::juce_core)
    add_test(NAME ChordPadsPanelTests COMMAND ChordPadsPanelTests)
    add_executable(MidiFxPanelTests tests/MidiFxPanelTests.cpp)
    target_include_directories(MidiFxPanelTests PRIVATE src)
    target_compile_definitions(MidiFxPanelTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(MidiFxPanelTests PRIVATE juce::juce_gui_basics juce::juce_events juce::juce_graphics juce::juce_core)
    add_test(NAME MidiFxPanelTests COMMAND MidiFxPanelTests)
    add_executable(SamplePreviewTests tests/SamplePreviewTests.cpp)
    target_include_directories(SamplePreviewTests PRIVATE src)
    add_test(NAME SamplePreviewTests COMMAND SamplePreviewTests)
    add_executable(SampleLibraryTests tests/SampleLibraryTests.cpp)
    target_include_directories(SampleLibraryTests PRIVATE src)
    target_compile_definitions(SampleLibraryTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(SampleLibraryTests PRIVATE juce::juce_audio_formats)
    add_test(NAME SampleLibraryTests COMMAND SampleLibraryTests)
    add_executable(SpliceDiscoveryTests tests/SpliceDiscoveryTests.cpp)
    target_include_directories(SpliceDiscoveryTests PRIVATE src)
    target_compile_definitions(SpliceDiscoveryTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(SpliceDiscoveryTests PRIVATE juce::juce_audio_formats)
    add_test(NAME SpliceDiscoveryTests COMMAND SpliceDiscoveryTests)

    add_executable(ToneEngineTests tests/ToneEngineTests.cpp)
    target_include_directories(ToneEngineTests PRIVATE src)
    target_compile_definitions(ToneEngineTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ToneEngineTests PRIVATE Ableton::Link juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_basics)
    add_test(NAME ToneEngineTests COMMAND ToneEngineTests)
    set_tests_properties(ToneEngineTests PROPERTIES TIMEOUT 120)   # 12-30 s in a Debug build; 30 s was timing out on CI runners

    add_executable(TimelinePlaybackTests tests/TimelinePlaybackTests.cpp)
    target_include_directories(TimelinePlaybackTests PRIVATE src)
    target_compile_definitions(TimelinePlaybackTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(TimelinePlaybackTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_basics juce::juce_audio_formats)
    add_test(NAME TimelinePlaybackTests COMMAND TimelinePlaybackTests)
    set_tests_properties(TimelinePlaybackTests PROPERTIES TIMEOUT 1200)   # about 8 minutes in a Debug build on CI runners

    # VST3 instruments on Channel Rack channels (T1-09 part 2): model, notes, engine, containment, controller.
    add_executable(RackPluginInstrumentTests tests/RackPluginInstrumentTests.cpp)
    target_include_directories(RackPluginInstrumentTests PRIVATE src)
    target_compile_definitions(RackPluginInstrumentTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(RackPluginInstrumentTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME RackPluginInstrumentTests COMMAND RackPluginInstrumentTests)
    add_executable(CallbackTimingTests tests/CallbackTimingTests.cpp)
    target_include_directories(CallbackTimingTests PRIVATE src)
    add_test(NAME CallbackTimingTests COMMAND CallbackTimingTests)
    add_executable(RackIntegrationTests tests/RackIntegrationTests.cpp)
    target_include_directories(RackIntegrationTests PRIVATE src)
    target_compile_definitions(RackIntegrationTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(RackIntegrationTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_basics)
    add_test(NAME RackIntegrationTests COMMAND RackIntegrationTests)
    set_tests_properties(RackIntegrationTests PROPERTIES TIMEOUT 180)   # Debug CI runs on main took up to 49 s of the old 60 s
    # LIVE-04: the same program with the engine's stage timers compiled in, for `--capacity-report --stages`.
    # Its own copy of the engine, so no other target is built with the timers. Not a test; build it by name.
    add_executable(RackStageReport EXCLUDE_FROM_ALL tests/RackIntegrationTests.cpp src/ToneEngine.cpp src/RackEngine.cpp src/SessionProject.cpp)
    target_include_directories(RackStageReport PRIVATE src)
    target_compile_definitions(RackStageReport PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ALIEN_STAGE_TIMING=1)
    target_link_libraries(RackStageReport PRIVATE Ableton::Link juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_basics)
    target_link_options(RackStageReport PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_executable(TrackCapacityTests tests/TrackCapacityTests.cpp)
    target_include_directories(TrackCapacityTests PRIVATE src)
    target_compile_definitions(TrackCapacityTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(TrackCapacityTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME TrackCapacityTests COMMAND TrackCapacityTests)
    set_tests_properties(TrackCapacityTests PROPERTIES TIMEOUT 600)   # about 190 s in a local Release build at 512 tracks
    add_executable(ProjectControllerTests tests/ProjectControllerTests.cpp)
    target_include_directories(ProjectControllerTests PRIVATE src)
    target_compile_definitions(ProjectControllerTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        ALIEN_STARTER_PACK_DIR="${ALIEN_STARTER_PACK}")
    target_link_libraries(ProjectControllerTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    # Its test functions hold many projects, and the rack model grew with key zones (T2-01): a Debug build overflowed Windows' default 1 MB stack.
    # Still needed with heap-backed Piano Roll clips (Debug CI segfaulted without it).
    # 64 MB since LIVE-04: the drum slice tests put several per-track tables for all 512 slots on the stack.
    target_link_options(ProjectControllerTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:67108864>")
    add_test(NAME ProjectControllerTests COMMAND ProjectControllerTests)
    set_tests_properties(ProjectControllerTests PROPERTIES TIMEOUT 180)   # about 40 s in a local Release build at 512 tracks; CI runners take longer
    # T1-04 D4: peak C++ heap while a full project is saved, opened, edited and exported (--report prints it).
    add_executable(MemoryPeakTests tests/MemoryPeakTests.cpp)
    target_include_directories(MemoryPeakTests PRIVATE src)
    target_compile_definitions(MemoryPeakTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(MemoryPeakTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME MemoryPeakTests COMMAND MemoryPeakTests)
    # The full-grid peak test saves, exports and repeatedly reopens a populated 32-by-64 project.
    # Debug takes about 5 minutes on a quiet dev machine (34 s when the grid was 16 by 32) and more on a CI runner,
    # so the 600 s ctest default timed out; the per-test value overrides ctest --timeout. CI's test step allows 45 minutes.
    set_tests_properties(MemoryPeakTests PROPERTIES TIMEOUT 1800)
    # Runs the real model on one file (docs/OWNER_TESTING.md). Not part of the default build.
    if(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
        add_executable(AlienStemRun EXCLUDE_FROM_ALL tests/StemRealRun.cpp src/OnnxStemExport.cpp)
        target_include_directories(AlienStemRun PRIVATE src)
        target_compile_definitions(AlienStemRun PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
        target_link_libraries(AlienStemRun PRIVATE AlienOnnxRuntime juce::juce_audio_formats juce::juce_cryptography juce::juce_dsp)
        add_custom_command(TARGET AlienStemRun POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ALIEN_STEM_RUNTIME_DLLS} $<TARGET_FILE_DIR:AlienStemRun>)
    endif()
    add_executable(StemSeparationTests tests/StemSeparationTests.cpp)
    target_include_directories(StemSeparationTests PRIVATE src tests)
    target_compile_definitions(StemSeparationTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(StemSeparationTests PRIVATE juce::juce_audio_formats juce::juce_cryptography juce::juce_dsp)
    add_test(NAME StemSeparationTests COMMAND StemSeparationTests)
    add_executable(CommandEngineTests tests/CommandEngineTests.cpp)
    target_include_directories(CommandEngineTests PRIVATE src tests)
    target_compile_definitions(CommandEngineTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(CommandEngineTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    # Keeps a whole ToneEngine and controller on the stack: a Debug build needs more than Windows' default 1 MB (16 MB since the track groove, MIDI-05, grew the command and track types; 32 MB since LIVE-04 doubled a clip's notes).
    target_link_options(CommandEngineTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:33554432>")
    add_test(NAME CommandEngineTests COMMAND CommandEngineTests)
    set_tests_properties(CommandEngineTests PROPERTIES TIMEOUT 180)   # a Debug run on CI took 43 s of the old 60 s before PARITY-32 added its checks
    add_executable(StockPresetTests tests/StockPresetTests.cpp)
    target_include_directories(StockPresetTests PRIVATE src)
    target_compile_definitions(StockPresetTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        "ALIEN_FIXTURES=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures\"")
    target_link_libraries(StockPresetTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics juce::juce_audio_utils juce::juce_gui_extra)
    target_link_options(StockPresetTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:33554432>")
    add_test(NAME StockPresetTests COMMAND StockPresetTests)
    set_tests_properties(StockPresetTests PROPERTIES TIMEOUT 300)
    add_executable(RackProjectTests tests/RackProjectTests.cpp)
    target_include_directories(RackProjectTests PRIVATE src)
    target_compile_definitions(RackProjectTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(RackProjectTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    # The rack model grew with granular settings on every channel (T2-01): a Debug build of these test functions,
    # which hold many rack projects, overflowed Windows' default 1 MB stack (CI SegFault).
    target_link_options(RackProjectTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME RackProjectTests COMMAND RackProjectTests)
    set_tests_properties(RackProjectTests PROPERTIES TIMEOUT 90)
    add_executable(ChannelRackViewTests tests/ChannelRackViewTests.cpp)
    target_include_directories(ChannelRackViewTests PRIVATE src)
    target_compile_definitions(ChannelRackViewTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        ALIEN_STARTER_PACK_DIR="${ALIEN_STARTER_PACK}")
    target_link_libraries(ChannelRackViewTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    # Each rig holds an engine, controller and rack projects; a Debug build overflows Windows' default 1 MB stack.
    target_link_options(ChannelRackViewTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME ChannelRackViewTests COMMAND ChannelRackViewTests)
    set_tests_properties(ChannelRackViewTests PROPERTIES TIMEOUT 120)
    add_executable(StepSequencerViewTests tests/StepSequencerViewTests.cpp)
    target_include_directories(StepSequencerViewTests PRIVATE src)
    target_compile_definitions(StepSequencerViewTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(StepSequencerViewTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    # The rig holds a controller; a Debug build overflows Windows' default 1 MB stack.
    target_link_options(StepSequencerViewTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME StepSequencerViewTests COMMAND StepSequencerViewTests)
    set_tests_properties(StepSequencerViewTests PROPERTIES TIMEOUT 120)
    add_executable(SongFlowTests tests/SongFlowTests.cpp)
    target_include_directories(SongFlowTests PRIVATE src)
    target_compile_definitions(SongFlowTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        ALIEN_STARTER_PACK_DIR="${ALIEN_STARTER_PACK}")
    target_link_libraries(SongFlowTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    # The detached-window checks hold whole controllers on the stack; a Debug build overflows Windows' default 1 MB stack.
    target_link_options(SongFlowTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME SongFlowTests COMMAND SongFlowTests)
    set_tests_properties(SongFlowTests PROPERTIES TIMEOUT 120)
    add_executable(TimelineViewTests tests/TimelineViewTests.cpp)
    target_include_directories(TimelineViewTests PRIVATE src)
    target_compile_definitions(TimelineViewTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(TimelineViewTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    # Each test keeps a whole engine, controller and view on the stack; a Debug build needs more than 1 MB.
    target_link_options(TimelineViewTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME TimelineViewTests COMMAND TimelineViewTests)
    set_tests_properties(TimelineViewTests PROPERTIES TIMEOUT 300)
    add_executable(MidiRecordingTests tests/MidiRecordingTests.cpp)
    target_include_directories(MidiRecordingTests PRIVATE src)
    target_compile_definitions(MidiRecordingTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(MidiRecordingTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME MidiRecordingTests COMMAND MidiRecordingTests)
    set_tests_properties(MidiRecordingTests PROPERTIES TIMEOUT 120)
    add_executable(SongRecordingTests tests/SongRecordingTests.cpp)
    target_include_directories(SongRecordingTests PRIVATE src)
    target_compile_definitions(SongRecordingTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(SongRecordingTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME SongRecordingTests COMMAND SongRecordingTests)
    set_tests_properties(SongRecordingTests PROPERTIES TIMEOUT 120)
    add_executable(SessionViewTests tests/SessionViewTests.cpp)
    target_include_directories(SessionViewTests PRIVATE src)
    target_compile_definitions(SessionViewTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(SessionViewTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra juce::juce_dsp
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    # Each test keeps a whole engine, controller and view on the stack; larger capacity profiles need more than 1 MiB.
    target_link_options(SessionViewTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME SessionViewTests COMMAND SessionViewTests)
    set_tests_properties(SessionViewTests PROPERTIES TIMEOUT 120)
    add_executable(CommandPaletteSearchTests tests/CommandPaletteSearchTests.cpp)
    target_include_directories(CommandPaletteSearchTests PRIVATE src)
    target_compile_definitions(CommandPaletteSearchTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(CommandPaletteSearchTests PRIVATE AlienStudioBranding juce::juce_gui_basics juce::juce_graphics juce::juce_events juce::juce_core)
    add_test(NAME CommandPaletteSearchTests COMMAND CommandPaletteSearchTests)
    set_tests_properties(CommandPaletteSearchTests PROPERTIES TIMEOUT 120)
    add_executable(CommandPaletteTests tests/CommandPaletteTests.cpp)
    target_include_directories(CommandPaletteTests PRIVATE src)
    target_compile_definitions(CommandPaletteTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(CommandPaletteTests PRIVATE AlienStudioBranding juce::juce_gui_basics juce::juce_graphics juce::juce_events juce::juce_core)
    add_test(NAME CommandPaletteTests COMMAND CommandPaletteTests)
    set_tests_properties(CommandPaletteTests PROPERTIES TIMEOUT 120)
    add_executable(HintBarTests tests/HintBarTests.cpp)
    target_include_directories(HintBarTests PRIVATE src)
    target_compile_definitions(HintBarTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(HintBarTests PRIVATE AlienStudioBranding juce::juce_gui_basics juce::juce_graphics juce::juce_events juce::juce_core)
    add_test(NAME HintBarTests COMMAND HintBarTests)
    set_tests_properties(HintBarTests PROPERTIES TIMEOUT 120)
    add_executable(PaletteCatalogTests tests/PaletteCatalogTests.cpp)
    target_include_directories(PaletteCatalogTests PRIVATE src)
    target_compile_definitions(PaletteCatalogTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PaletteCatalogTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_graphics juce::juce_events juce::juce_core)
    add_test(NAME PaletteCatalogTests COMMAND PaletteCatalogTests)
    set_tests_properties(PaletteCatalogTests PROPERTIES TIMEOUT 120)
    add_executable(AppearanceTests tests/AppearanceTests.cpp)
    target_include_directories(AppearanceTests PRIVATE src)
    target_compile_definitions(AppearanceTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(AppearanceTests PRIVATE AlienStudioBranding juce::juce_gui_basics juce::juce_gui_extra juce::juce_graphics juce::juce_events juce::juce_core)
    add_test(NAME AppearanceTests COMMAND AppearanceTests)
    set_tests_properties(AppearanceTests PROPERTIES TIMEOUT 120)
    add_executable(LocalisationTests tests/LocalisationTests.cpp)
    target_include_directories(LocalisationTests PRIVATE src)
    target_compile_definitions(LocalisationTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    # The audio modules are for PianoRollEditor.h, whose texts this test reads in both languages.
    target_link_libraries(LocalisationTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats
        juce::juce_audio_basics juce::juce_gui_basics juce::juce_gui_extra juce::juce_graphics juce::juce_events juce::juce_core)
    add_test(NAME LocalisationTests COMMAND LocalisationTests)
    set_tests_properties(LocalisationTests PROPERTIES TIMEOUT 120)
    # UISCALE-05: the command registry, and the keymap, palette and menus that read it.
    add_executable(CommandRegistryTests tests/CommandRegistryTests.cpp)
    target_include_directories(CommandRegistryTests PRIVATE src)
    target_compile_definitions(CommandRegistryTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(CommandRegistryTests PRIVATE AlienStudioBranding juce::juce_gui_basics juce::juce_gui_extra juce::juce_graphics juce::juce_events juce::juce_core)
    add_test(NAME CommandRegistryTests COMMAND CommandRegistryTests)
    set_tests_properties(CommandRegistryTests PROPERTIES TIMEOUT 120)
    # UISCALE-07: the change notifications the controller publishes, and the views that refresh from them.
    add_executable(ProjectChangesTests tests/ProjectChangesTests.cpp)
    target_include_directories(ProjectChangesTests PRIVATE src)
    target_compile_definitions(ProjectChangesTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(ProjectChangesTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra juce::juce_dsp
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    target_link_options(ProjectChangesTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME ProjectChangesTests COMMAND ProjectChangesTests)
    set_tests_properties(ProjectChangesTests PROPERTIES TIMEOUT 120)
    # UISCALE-08: the coordinators split out of MainComponent.h, each built and driven without the main window.
    add_executable(CoordinatorTests tests/CoordinatorTests.cpp)
    target_include_directories(CoordinatorTests PRIVATE src)
    target_compile_definitions(CoordinatorTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(CoordinatorTests PRIVATE juce::juce_cryptography AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra juce::juce_dsp
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics juce::juce_osc)
    target_link_options(CoordinatorTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME CoordinatorTests COMMAND CoordinatorTests)
    set_tests_properties(CoordinatorTests PROPERTIES TIMEOUT 120)
endif()

if(BUILD_TESTING)
    add_executable(TypingPianoTests tests/TypingPianoTests.cpp)
    target_include_directories(TypingPianoTests PRIVATE src)
    add_test(NAME TypingPianoTests COMMAND TypingPianoTests)
endif()

if(BUILD_TESTING)
    add_executable(TypingPianoFocusTests tests/TypingPianoFocusTests.cpp)
    target_include_directories(TypingPianoFocusTests PRIVATE src)
    target_compile_definitions(TypingPianoFocusTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(TypingPianoFocusTests PRIVATE juce::juce_gui_basics juce::juce_audio_basics juce::juce_audio_devices)
    add_test(NAME TypingPianoFocusTests COMMAND TypingPianoFocusTests)
    set_tests_properties(TypingPianoFocusTests PROPERTIES TIMEOUT 30)
endif()

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(ALIEN_STUDIO_BRANDING_TEST_ARGS
        --assets "${CMAKE_CURRENT_SOURCE_DIR}/assets/branding")
    if(WIN32)
        list(APPEND ALIEN_STUDIO_BRANDING_TEST_ARGS --exe "$<TARGET_FILE:AlienStudio>")
    endif()
    add_test(NAME BrandingAssets
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_branding.py"
            ${ALIEN_STUDIO_BRANDING_TEST_ARGS})
    add_test(NAME DjInstallerScript
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_dj_installer.py")
endif()

if(BUILD_TESTING)
    add_executable(ArrangementTests tests/ArrangementTests.cpp)
    target_include_directories(ArrangementTests PRIVATE src)
    target_compile_definitions(ArrangementTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ArrangementTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats)
    add_test(NAME ArrangementTests COMMAND ArrangementTests)
endif()

if(BUILD_TESTING)
    add_executable(ExportFormatTests tests/ExportFormatTests.cpp)
    target_include_directories(ExportFormatTests PRIVATE src)
    target_compile_definitions(ExportFormatTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ExportFormatTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats)
    add_test(NAME ExportFormatTests COMMAND ExportFormatTests)
endif()

if(BUILD_TESTING)
    add_executable(DdpExportTests tests/DdpExportTests.cpp)
    target_include_directories(DdpExportTests PRIVATE src)
    target_compile_definitions(DdpExportTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(DdpExportTests PRIVATE juce::juce_audio_formats juce::juce_cryptography)
    add_test(NAME DdpExportTests COMMAND DdpExportTests)
endif()

if(BUILD_TESTING)
    add_executable(ProjectDiffTests tests/ProjectDiffTests.cpp)
    target_include_directories(ProjectDiffTests PRIVATE src)
    target_compile_definitions(ProjectDiffTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ProjectDiffTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats)
    add_test(NAME ProjectDiffTests COMMAND ProjectDiffTests)
endif()

if(BUILD_TESTING)
    add_executable(ProjectMergeTests tests/ProjectMergeTests.cpp)
    target_include_directories(ProjectMergeTests PRIVATE src)
    target_compile_definitions(ProjectMergeTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(ProjectMergeTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats)
    add_test(NAME ProjectMergeTests COMMAND ProjectMergeTests)
endif()

if(BUILD_TESTING)
    add_executable(AudioToolsTests tests/AudioToolsTests.cpp)
    target_include_directories(AudioToolsTests PRIVATE src)
    target_compile_definitions(AudioToolsTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(AudioToolsTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats)
    add_test(NAME AudioToolsTests COMMAND AudioToolsTests)
endif()

if(BUILD_TESTING)
    add_executable(PluginRuntimeTests tests/PluginRuntimeTests.cpp)
    target_include_directories(PluginRuntimeTests PRIVATE src)
    target_compile_definitions(PluginRuntimeTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(PluginRuntimeTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices)
    add_test(NAME PluginRuntimeTests COMMAND PluginRuntimeTests)

    # Return tracks and sends: mixing, delay compensation, format, undo and the mixer/plugin panels.
    add_executable(MixerRoutingTests tests/MixerRoutingTests.cpp)
    target_include_directories(MixerRoutingTests PRIVATE src)
    target_compile_definitions(MixerRoutingTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(MixerRoutingTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    # The rack model grew a custom synth patch on every channel (PARITY-15): a Debug build overflowed the default 1 MB stack (CI SegFault).
    target_link_options(MixerRoutingTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME MixerRoutingTests COMMAND MixerRoutingTests)

    add_executable(OscControlTests tests/OscControlTests.cpp)
    target_include_directories(OscControlTests PRIVATE src)
    target_compile_definitions(OscControlTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(OscControlTests PRIVATE juce::juce_osc juce::juce_events juce::juce_core juce::juce_gui_basics)
    add_test(NAME OscControlTests COMMAND OscControlTests)
    set_tests_properties(OscControlTests PROPERTIES TIMEOUT 120)

    add_executable(AudioOutputFallbackTests tests/AudioOutputFallbackTests.cpp)
    target_include_directories(AudioOutputFallbackTests PRIVATE src)
    add_test(NAME AudioOutputFallbackTests COMMAND AudioOutputFallbackTests)
    set_tests_properties(AudioOutputFallbackTests PROPERTIES TIMEOUT 60)

    # Sidechain inputs (MIX-04): the stock compressor keyed by another track.
    add_executable(StockEffectAllocationTests tests/StockEffectAllocationTests.cpp)
    target_include_directories(StockEffectAllocationTests PRIVATE src)
    target_compile_definitions(StockEffectAllocationTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(StockEffectAllocationTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME StockEffectAllocationTests COMMAND StockEffectAllocationTests)
    set_tests_properties(StockEffectAllocationTests PROPERTIES TIMEOUT 120)
    add_executable(SidechainTests tests/SidechainTests.cpp)
    target_include_directories(SidechainTests PRIVATE src)
    target_compile_definitions(SidechainTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(SidechainTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME SidechainTests COMMAND SidechainTests)
    add_executable(PianoRollKeyboardTests tests/PianoRollKeyboardTests.cpp)
    target_include_directories(PianoRollKeyboardTests PRIVATE src)
    target_compile_definitions(PianoRollKeyboardTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PianoRollKeyboardTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PianoRollKeyboardTests COMMAND PianoRollKeyboardTests)

    # UISCALE-03: what the custom-painted editors (timeline, piano roll, channel rack grid, step note grid) tell a screen reader.
    add_executable(AccessibleCanvasTests tests/AccessibleCanvasTests.cpp)
    target_include_directories(AccessibleCanvasTests PRIVATE src tests)
    target_compile_definitions(AccessibleCanvasTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        ALIEN_STARTER_PACK_DIR="${ALIEN_STARTER_PACK}")
    target_link_libraries(AccessibleCanvasTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    # It holds engines, controllers and whole views; a Debug build overflows Windows' default 1 MB stack.
    target_link_options(AccessibleCanvasTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME AccessibleCanvasTests COMMAND AccessibleCanvasTests)
    set_tests_properties(AccessibleCanvasTests PROPERTIES TIMEOUT 120)

    # UISCALE-06: every workspace view keeps its controls on screen in the smallest main window, also at 125% and 150% UI scale.
    add_executable(WorkspaceLayoutTests tests/WorkspaceLayoutTests.cpp)
    target_include_directories(WorkspaceLayoutTests PRIVATE src tests)
    target_compile_definitions(WorkspaceLayoutTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        ALIEN_STARTER_PACK_DIR="${ALIEN_STARTER_PACK}")
    target_link_libraries(WorkspaceLayoutTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra juce::juce_dsp
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    # It holds an engine, a controller and all nine views; a Debug build overflows Windows' default 1 MB stack.
    # LIVE-04: its view checks keep several engines on the stack (a Debug frame of 11 MB at 512 tracks).
    target_link_options(WorkspaceLayoutTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:67108864>")
    add_test(NAME WorkspaceLayoutTests COMMAND WorkspaceLayoutTests)
    set_tests_properties(WorkspaceLayoutTests PROPERTIES TIMEOUT 120)

    # Piano-roll pitch rows (PROD-06 part 2): All / Used / Scale rows, scale shading, gestures on hidden rows.
    add_executable(PianoRollPitchViewTests tests/PianoRollPitchViewTests.cpp)
    target_include_directories(PianoRollPitchViewTests PRIVATE src)
    target_compile_definitions(PianoRollPitchViewTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PianoRollPitchViewTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PianoRollPitchViewTests COMMAND PianoRollPitchViewTests)

    # Group buses (MIX-03): track output routing, bus strips and FX, solo, delay compensation, format, undo, stems.
    add_executable(GroupBusTests tests/GroupBusTests.cpp)
    target_include_directories(GroupBusTests PRIVATE src)
    target_compile_definitions(GroupBusTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(GroupBusTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    # The rack model grew a custom synth patch on every channel (PARITY-15): a Debug build overflowed the default 1 MB stack (CI SegFault).
    target_link_options(GroupBusTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME GroupBusTests COMMAND GroupBusTests)

    # Flexible returns (MIX-05): adding, removing and renaming returns, more than four, format, undo, panels, stems.
    # Plugin parameter automation playback (T1-09 part 3): lanes drive parameters by instance ID; the editor.
    add_executable(PluginAutomationPlaybackTests tests/PluginAutomationPlaybackTests.cpp)
    target_include_directories(PluginAutomationPlaybackTests PRIVATE src)
    target_compile_definitions(PluginAutomationPlaybackTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PluginAutomationPlaybackTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PluginAutomationPlaybackTests COMMAND PluginAutomationPlaybackTests)
    add_executable(PluginExportParityTests tests/PluginExportParityTests.cpp)
    target_include_directories(PluginExportParityTests PRIVATE src)
    target_compile_definitions(PluginExportParityTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PluginExportParityTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PluginExportParityTests COMMAND PluginExportParityTests)
    # PARITY-38: the instance that renders ARA crossfade tails follows the insert's settings.
    add_executable(AraTailMirrorTests tests/AraTailMirrorTests.cpp)
    target_include_directories(AraTailMirrorTests PRIVATE src)
    target_compile_definitions(AraTailMirrorTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(AraTailMirrorTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics)
    add_test(NAME AraTailMirrorTests COMMAND AraTailMirrorTests)
    add_executable(FlexibleReturnTests tests/FlexibleReturnTests.cpp)
    target_include_directories(FlexibleReturnTests PRIVATE src)
    target_compile_definitions(FlexibleReturnTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(FlexibleReturnTests PRIVATE AlienStudioBranding juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    # Keeps a ProjectController on the stack, like the other controller tests.
    target_link_options(FlexibleReturnTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME FlexibleReturnTests COMMAND FlexibleReturnTests)

    # Containment of crashes inside plugin code. Plain C++ (no JUCE): it really faults on purpose.
    add_executable(FaultGuardTests tests/FaultGuardTests.cpp)
    target_include_directories(FaultGuardTests PRIVATE src)
    target_link_libraries(FaultGuardTests PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    add_test(NAME FaultGuardTests COMMAND FaultGuardTests)

    # Out-of-process plugin hosting, part 1 (roadmap 8.2): shared-memory rings, bounded audio exchange,
    # watchdog and a real worker process that crashes, hangs and is orphaned. Plain C++ (no JUCE, no plugin).
    add_executable(SandboxTransportTests tests/SandboxTransportTests.cpp)
    target_include_directories(SandboxTransportTests PRIVATE src)
    target_link_libraries(SandboxTransportTests PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    add_test(NAME SandboxTransportTests COMMAND SandboxTransportTests)

    # DJ-01: the optional DJ module loader against real libraries (good, wrong version, cannot start, wrong exports).
    # Plain C++ (no JUCE). The module itself is the AlienDJ target below; the test libraries are the same
    # source compiled to report another version or to fail to start.
    add_library(AlienDJTestBadAbi SHARED src/dj/DjModule.cpp)
    target_compile_definitions(AlienDJTestBadAbi PRIVATE ALIEN_DJ_TEST_ABI_OFFSET=1)
    add_library(AlienDJTestCreateFails SHARED src/dj/DjModule.cpp)
    target_compile_definitions(AlienDJTestCreateFails PRIVATE ALIEN_DJ_TEST_CREATE_FAILS=1)
    add_library(AlienDJTestNoFunctions SHARED tests/dj/DjTestNoFunctions.cpp)
    # DJ-02: the two-deck engine without a device (plain C++, no JUCE).
    add_executable(DjEngineTests tests/DjEngineTests.cpp)
    target_include_directories(DjEngineTests PRIVATE src)
    target_compile_features(DjEngineTests PRIVATE cxx_std_20)
    target_link_libraries(DjEngineTests PRIVATE Threads::Threads)
    add_test(NAME DjEngineTests COMMAND DjEngineTests)
    # DJ-04: the channel strip (EQ, kill, filter), plain C++.
    add_executable(DjFxChainTests tests/DjFxChainTests.cpp)
    target_include_directories(DjFxChainTests PRIVATE src)
    target_compile_definitions(DjFxChainTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(DjFxChainTests PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads)
    add_test(NAME DjFxChainTests COMMAND DjFxChainTests)
    set_tests_properties(DjFxChainTests PROPERTIES TIMEOUT 120)

    add_executable(DjMixerTests tests/DjMixerTests.cpp)
    target_include_directories(DjMixerTests PRIVATE src)
    target_compile_features(DjMixerTests PRIVATE cxx_std_20)
    add_test(NAME DjMixerTests COMMAND DjMixerTests)
    # DJ-07: recording the DJ output to a WAV.
    add_executable(DjControlTests tests/DjControlTests.cpp)
    target_include_directories(DjControlTests PRIVATE src)
    target_compile_features(DjControlTests PRIVATE cxx_std_20)
    target_compile_definitions(DjControlTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(DjControlTests PRIVATE juce::juce_core Threads::Threads)
    add_test(NAME DjControlTests COMMAND DjControlTests)
    set_tests_properties(DjControlTests PROPERTIES TIMEOUT 60)
    add_executable(DjRecorderTests tests/DjRecorderTests.cpp)
    target_include_directories(DjRecorderTests PRIVATE src)
    target_compile_definitions(DjRecorderTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(DjRecorderTests PRIVATE juce::juce_audio_formats Threads::Threads)
    add_test(NAME DjRecorderTests COMMAND DjRecorderTests)
    set_tests_properties(DjRecorderTests PROPERTIES TIMEOUT 60)
    # DJ-07: the window's layout, with the real module.
    add_executable(DjPanelLayoutTests tests/DjPanelLayoutTests.cpp)
    target_include_directories(DjPanelLayoutTests PRIVATE src)
    target_compile_features(DjPanelLayoutTests PRIVATE cxx_std_20)
    target_compile_definitions(DjPanelLayoutTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(DjPanelLayoutTests PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp
        juce::juce_gui_basics juce::juce_gui_extra Threads::Threads ${CMAKE_DL_LIBS})
    add_dependencies(DjPanelLayoutTests AlienDJ)
    add_test(NAME DjPanelLayoutTests COMMAND DjPanelLayoutTests $<TARGET_FILE:AlienDJ>)
    set_tests_properties(DjPanelLayoutTests PROPERTIES TIMEOUT 120)
    # Draws pictures for docs/manual from the real windows. Built only when asked for by name.
    add_executable(ManualScreenshots EXCLUDE_FROM_ALL tests/ManualScreenshots.cpp)
    target_include_directories(ManualScreenshots PRIVATE src)
    target_compile_features(ManualScreenshots PRIVATE cxx_std_20)
    target_compile_definitions(ManualScreenshots PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        ALIEN_STARTER_PACK_DIR="${ALIEN_STARTER_PACK}")
    target_link_libraries(ManualScreenshots PRIVATE juce::juce_cryptography AlienStudioBranding Ableton::Link juce::juce_audio_processors juce::juce_audio_utils juce::juce_audio_formats
        juce::juce_audio_devices juce::juce_audio_basics juce::juce_dsp juce::juce_gui_basics juce::juce_gui_extra Threads::Threads ${CMAKE_DL_LIBS})
    target_link_options(ManualScreenshots PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_dependencies(ManualScreenshots AlienDJ)
    # DJ-03: beat grid and track analysis (needs the sample tempo and key detectors, which use JUCE).
    add_executable(DjBeatGridTests tests/DjBeatGridTests.cpp)
    target_include_directories(DjBeatGridTests PRIVATE src)
    target_compile_definitions(DjBeatGridTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(DjBeatGridTests PRIVATE juce::juce_audio_formats Threads::Threads)
    add_test(NAME DjBeatGridTests COMMAND DjBeatGridTests)
    set_tests_properties(DjBeatGridTests PROPERTIES TIMEOUT 120)
    add_executable(DjModuleLoaderTests tests/DjModuleLoaderTests.cpp)
    target_include_directories(DjModuleLoaderTests PRIVATE src)
    target_compile_features(DjModuleLoaderTests PRIVATE cxx_std_20)
    target_link_libraries(DjModuleLoaderTests PRIVATE ${CMAKE_DL_LIBS})
    add_dependencies(DjModuleLoaderTests AlienDJ AlienDJTestBadAbi AlienDJTestCreateFails AlienDJTestNoFunctions)
    add_test(NAME DjModuleLoaderTests COMMAND DjModuleLoaderTests
        $<TARGET_FILE:AlienDJ> $<TARGET_FILE:AlienDJTestBadAbi> $<TARGET_FILE:AlienDJTestCreateFails> $<TARGET_FILE:AlienDJTestNoFunctions>)

    # Part 2 / B7: host client + AlienPluginWorker load a real VST3 over the transport (when the test plugin builds).

    # Discrete channel layouts and surround monitor prefs (C3 slice 1; Atmos deferred).
    add_executable(ChannelLayoutTests tests/ChannelLayoutTests.cpp)
    target_include_directories(ChannelLayoutTests PRIVATE src)
    target_compile_definitions(ChannelLayoutTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ChannelLayoutTests PRIVATE juce::juce_core juce::juce_audio_devices)
    add_test(NAME ChannelLayoutTests COMMAND ChannelLayoutTests)

    # The host surviving plugins that crash, throw or emit NaN (test plugins that really do).
    # Plugin blocklist (T1-09): crashed plugins remembered and refused, allowed again, startup-scan switch.
    add_executable(PluginBlocklistTests tests/PluginBlocklistTests.cpp)
    target_include_directories(PluginBlocklistTests PRIVATE src)
    target_compile_definitions(PluginBlocklistTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(PluginBlocklistTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PluginBlocklistTests COMMAND PluginBlocklistTests)
    add_executable(PluginLibraryTests tests/PluginLibraryTests.cpp)
    target_include_directories(PluginLibraryTests PRIVATE src)
    target_compile_definitions(PluginLibraryTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(PluginLibraryTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PluginLibraryTests COMMAND PluginLibraryTests)
    add_executable(PluginFaultTests tests/PluginFaultTests.cpp)
    target_include_directories(PluginFaultTests PRIVATE src)
    target_compile_definitions(PluginFaultTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(PluginFaultTests PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads ${CMAKE_DL_LIBS})
    target_link_options(PluginFaultTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:67108864>")
    add_test(NAME PluginFaultTests COMMAND PluginFaultTests)

    # Plugin discovery and scanning. ScanChildHelper behaves like "--scan-vst3" but crashes, hangs or
    # floods its output on request, so the scanner's process handling is tested against real failures.
    add_executable(ScanChildHelper tests/ScanChildHelper.cpp)
    target_include_directories(ScanChildHelper PRIVATE src)
    target_compile_definitions(ScanChildHelper PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ScanChildHelper PRIVATE juce::juce_audio_processors juce::juce_gui_basics Threads::Threads ${CMAKE_DL_LIBS})
    add_executable(PluginScanTests tests/PluginScanTests.cpp)
    add_dependencies(PluginScanTests ScanChildHelper)
    if(WIN32)
        # A library whose dependency the test leaves behind, so the scan's "what is missing" message is real.
        add_library(ScanMissingLibrary SHARED tests/TestLibs/ScanMissingLibrary.cpp)
        add_library(ScanNeedsLibrary SHARED tests/TestLibs/ScanNeedsLibrary.cpp)
        target_link_libraries(ScanNeedsLibrary PRIVATE ScanMissingLibrary)
        # Apart from the test programs, whose own folder Windows searches for libraries.
        set_target_properties(ScanMissingLibrary ScanNeedsLibrary PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/scan-test-libs)
        target_compile_definitions(PluginScanTests PRIVATE SCAN_NEEDS_LIBRARY="$<TARGET_FILE:ScanNeedsLibrary>")
        add_dependencies(PluginScanTests ScanNeedsLibrary)
    endif()
    target_include_directories(PluginScanTests PRIVATE src)
    target_compile_definitions(PluginScanTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(PluginScanTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics Threads::Threads ${CMAKE_DL_LIBS})
    add_test(NAME PluginScanTests COMMAND PluginScanTests)
    set_tests_properties(PluginScanTests PROPERTIES TIMEOUT 300)

    # The compatibility battery, run in-process against a plugin that misbehaves on request.
    add_executable(PluginPanelTests tests/PluginPanelTests.cpp)
    target_include_directories(PluginPanelTests PRIVATE src)
    target_compile_definitions(PluginPanelTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PluginPanelTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME PluginPanelTests COMMAND PluginPanelTests)
    set_tests_properties(PluginPanelTests PROPERTIES TIMEOUT 120)
    add_executable(PluginCheckTests tests/PluginCheckTests.cpp)
    target_include_directories(PluginCheckTests PRIVATE src tests)
    target_compile_definitions(PluginCheckTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PluginCheckTests PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads ${CMAKE_DL_LIBS})
    add_test(NAME PluginCheckTests COMMAND PluginCheckTests)
    set_tests_properties(PluginCheckTests PROPERTIES TIMEOUT 300)

    # CLAP host (PARITY-38): a plain-C++ CLAP gain effect (and a CLAP instrument, which is listed by neither scan nor host
    # yet) loaded through ClapPluginFormat: scan, create, process, parameters, state, latency, refusals.
    add_library(AlienClapTestPlugin MODULE tests/TestPlugin/ClapGainPlugin.cpp)
    target_link_libraries(AlienClapTestPlugin PRIVATE clap)
    set_target_properties(AlienClapTestPlugin PROPERTIES PREFIX "" SUFFIX ".clap" OUTPUT_NAME "AlienClapTestPlugin")
    add_executable(ClapHostTests tests/ClapHostTests.cpp)
    add_dependencies(ClapHostTests AlienClapTestPlugin)
    target_include_directories(ClapHostTests PRIVATE src)
    target_compile_definitions(ClapHostTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ALIEN_PLUGINHOST_CLAP=1)
    target_link_libraries(ClapHostTests PRIVATE clap juce::juce_audio_processors juce::juce_gui_basics Threads::Threads ${CMAKE_DL_LIBS})
    add_test(NAME ClapHostTests COMMAND ClapHostTests "$<TARGET_FILE:AlienClapTestPlugin>")
    set_tests_properties(ClapHostTests PROPERTIES TIMEOUT 120)

    # A real VST3 that misbehaves on request (behaviour comes from the ALIEN_TEST_PLUGIN environment variable).
    # It is only ever built next to the tests: not installed, not copied into any plugin folder.
    option(ALIEN_BUILD_TEST_PLUGIN "Build the misbehaving test VST3 and the end-to-end plugin tests" ON)
    if(ALIEN_BUILD_TEST_PLUGIN)
        juce_add_plugin(AlienTestPlugin
            COMPANY_NAME "Alien Studio" PRODUCT_NAME "Alien Test Plugin"
            PLUGIN_MANUFACTURER_CODE Alns PLUGIN_CODE Atpl
            # The fixture can act as an instrument via ALIEN_TEST_PLUGIN; VST3 event buses are declared at build time.
            FORMATS VST3 IS_SYNTH FALSE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE
            COPY_PLUGIN_AFTER_BUILD FALSE VST3_CATEGORIES Fx)
        target_sources(AlienTestPlugin PRIVATE tests/TestPlugin/TestPluginEntry.cpp)
        target_compile_definitions(AlienTestPlugin PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
        target_link_libraries(AlienTestPlugin PRIVATE juce::juce_audio_utils juce::juce_audio_processors)
        get_target_property(ALIEN_TEST_VST3_FILE AlienTestPlugin_VST3 JUCE_PLUGIN_ARTEFACT_FILE)

        add_executable(PluginEndToEndTests tests/PluginEndToEndTests.cpp)
        add_dependencies(PluginEndToEndTests AlienTestPlugin_VST3 AlienPluginCheck)
        target_include_directories(PluginEndToEndTests PRIVATE src tests)
        target_compile_definitions(PluginEndToEndTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ${ALIEN_PLUGIN_HOST_DEFINES} JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(PluginEndToEndTests PRIVATE clap juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads ${CMAKE_DL_LIBS})
        target_link_options(PluginEndToEndTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:67108864>")
        add_test(NAME PluginEndToEndTests COMMAND PluginEndToEndTests "$<TARGET_FILE:AlienPluginCheck>" "${ALIEN_TEST_VST3_FILE}")
        set_tests_properties(PluginEndToEndTests PROPERTIES TIMEOUT 900)

        add_executable(SandboxPluginTests tests/SandboxPluginTests.cpp)
        add_dependencies(SandboxPluginTests AlienTestPlugin_VST3 AlienPluginWorker)
        target_include_directories(SandboxPluginTests PRIVATE src)
        target_compile_definitions(SandboxPluginTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(SandboxPluginTests PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads ${CMAKE_DL_LIBS})
        add_test(NAME SandboxPluginTests COMMAND SandboxPluginTests "$<TARGET_FILE:AlienPluginWorker>" "${ALIEN_TEST_VST3_FILE}")
        set_tests_properties(SandboxPluginTests PROPERTIES TIMEOUT 300)

        # The ARA SDK's own test plug-in (PARITY-38), as VST3. It needs Steinberg's whole VST3 SDK (MIT since 3.8), which only
        # this test build fetches. Built as an external project: the SDK's CMake changes global settings, and by default
        # ARA_Examples installs its plug-ins into the system's plug-in folders, which is switched off here.
        if(ALIEN_PLUGINHOST_ARA AND WIN32)
            FetchContent_Declare(Vst3Sdk GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git GIT_TAG v3.8.0_build_66 GIT_SHALLOW TRUE
                GIT_SUBMODULES base cmake pluginterfaces public.sdk SOURCE_SUBDIR headers-only)
            FetchContent_MakeAvailable(Vst3Sdk)
            include(ExternalProject)
            ExternalProject_Add(AraTestPlugIn
                SOURCE_DIR "${arasdk_SOURCE_DIR}/ARA_Examples"
                BINARY_DIR "${CMAKE_BINARY_DIR}/ara-examples"
                CMAKE_ARGS "-DARA_VST3_SDK_DIR=${vst3sdk_SOURCE_DIR}" -DARA_SETUP_DEBUGGING=OFF
                    -DSMTG_CREATE_PLUGIN_LINK=OFF -DSMTG_RUN_VST_VALIDATOR=OFF
                BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config $<CONFIG> --target ARATestPlugInVST3 --parallel 1
                INSTALL_COMMAND "")

            add_executable(AraHostTests tests/AraHostTests.cpp)
            add_dependencies(AraHostTests AraTestPlugIn AlienTestPlugin_VST3)
            target_include_directories(AraHostTests PRIVATE src)
            target_compile_definitions(AraHostTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ${ALIEN_PLUGIN_HOST_DEFINES} JUCE_MODAL_LOOPS_PERMITTED=1)
            target_link_libraries(AraHostTests PRIVATE clap juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads ${CMAKE_DL_LIBS})
            add_test(NAME AraHostTests COMMAND AraHostTests "${CMAKE_BINARY_DIR}/ara-examples" $<CONFIG> "${ALIEN_TEST_VST3_FILE}")
            set_tests_properties(AraHostTests PROPERTIES TIMEOUT 300)

            add_executable(SandboxAraTests tests/SandboxAraTests.cpp)
            add_dependencies(SandboxAraTests AraTestPlugIn AlienPluginWorker)
            target_include_directories(SandboxAraTests PRIVATE src)
            target_compile_definitions(SandboxAraTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ${ALIEN_PLUGIN_HOST_DEFINES} JUCE_MODAL_LOOPS_PERMITTED=1)
            target_link_libraries(SandboxAraTests PRIVATE clap juce::juce_audio_processors juce::juce_audio_utils juce::juce_audio_devices juce::juce_audio_formats juce::juce_gui_basics juce::juce_gui_extra Threads::Threads ${CMAKE_DL_LIBS})
            target_link_options(SandboxAraTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
            add_test(NAME SandboxAraTests COMMAND SandboxAraTests "$<TARGET_FILE:AlienPluginWorker>" "${CMAKE_BINARY_DIR}/ara-examples" $<CONFIG>)
            set_tests_properties(SandboxAraTests PROPERTIES TIMEOUT 300)

            # The same crossfade through export and freeze: a fresh engine, host and coordinator, rendered to a WAV.
            add_executable(SandboxAraExportTests tests/SandboxAraExportTests.cpp)
            add_dependencies(SandboxAraExportTests AraTestPlugIn AlienPluginWorker)
            target_include_directories(SandboxAraExportTests PRIVATE src)
            target_compile_definitions(SandboxAraExportTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ${ALIEN_PLUGIN_HOST_DEFINES} JUCE_MODAL_LOOPS_PERMITTED=1)
            target_link_libraries(SandboxAraExportTests PRIVATE clap AlienStudioBranding Ableton::Link juce::juce_audio_processors juce::juce_audio_utils juce::juce_audio_devices juce::juce_audio_formats juce::juce_gui_basics juce::juce_gui_extra juce::juce_osc juce::juce_dsp Threads::Threads ${CMAKE_DL_LIBS})
            target_link_options(SandboxAraExportTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
            add_test(NAME SandboxAraExportTests COMMAND SandboxAraExportTests "$<TARGET_FILE:AlienPluginWorker>" "${CMAKE_BINARY_DIR}/ara-examples" $<CONFIG>)
            set_tests_properties(SandboxAraExportTests PROPERTIES TIMEOUT 300)
        endif()
    endif()
endif()

if(BUILD_TESTING)
    add_executable(StockDspTests tests/StockDspTests.cpp)
    target_include_directories(StockDspTests PRIVATE src)
    add_test(NAME StockDspTests COMMAND StockDspTests)

    add_executable(LooperDspTests tests/LooperDspTests.cpp)
    target_include_directories(LooperDspTests PRIVATE src)
    add_test(NAME LooperDspTests COMMAND LooperDspTests)

    add_executable(CrossoverTests tests/CrossoverTests.cpp)
    target_include_directories(CrossoverTests PRIVATE src)
    add_test(NAME CrossoverTests COMMAND CrossoverTests)

    add_executable(PatcherGraphTests tests/PatcherGraphTests.cpp)
    target_include_directories(PatcherGraphTests PRIVATE src)
    add_test(NAME PatcherGraphTests COMMAND PatcherGraphTests)

    add_executable(TakeCompTests tests/TakeCompTests.cpp)
    target_include_directories(TakeCompTests PRIVATE src)
    add_test(NAME TakeCompTests COMMAND TakeCompTests)

    add_executable(ChordDetectTests tests/ChordDetectTests.cpp)
    target_include_directories(ChordDetectTests PRIVATE src)
    add_test(NAME ChordDetectTests COMMAND ChordDetectTests)
    set_tests_properties(ChordDetectTests PROPERTIES TIMEOUT 60)

    add_executable(TimelineTests tests/TimelineTests.cpp)
    target_include_directories(TimelineTests PRIVATE src)
    target_link_libraries(TimelineTests PRIVATE Threads::Threads)
    add_test(NAME TimelineTests COMMAND TimelineTests)
    add_executable(Sf2Tests tests/Sf2Tests.cpp)
    target_include_directories(Sf2Tests PRIVATE src tests)
    add_test(NAME Sf2Tests COMMAND Sf2Tests)
    set_tests_properties(Sf2Tests PROPERTIES TIMEOUT 120)
    add_executable(AraDocumentModelTests tests/AraDocumentModelTests.cpp)
    target_include_directories(AraDocumentModelTests PRIVATE src)
    target_link_libraries(AraDocumentModelTests PRIVATE Threads::Threads)
    add_test(NAME AraDocumentModelTests COMMAND AraDocumentModelTests)
    add_executable(ClipLibraryTests tests/ClipLibraryTests.cpp)
    target_include_directories(ClipLibraryTests PRIVATE src)
    target_link_libraries(ClipLibraryTests PRIVATE Threads::Threads)
    add_test(NAME ClipLibraryTests COMMAND ClipLibraryTests)

    add_executable(RackLibraryTests tests/RackLibraryTests.cpp)
    target_include_directories(RackLibraryTests PRIVATE src)
    target_link_libraries(RackLibraryTests PRIVATE Threads::Threads)
    add_test(NAME RackLibraryTests COMMAND RackLibraryTests)

    # MIDI-09: project tunings and the Scala parser.
    add_executable(TuningTests tests/TuningTests.cpp)
    target_include_directories(TuningTests PRIVATE src)
    add_test(NAME TuningTests COMMAND TuningTests)

    add_executable(RackModelTests tests/RackModelTests.cpp)
    target_include_directories(RackModelTests PRIVATE src)
    target_link_libraries(RackModelTests PRIVATE Threads::Threads)
    add_test(NAME RackModelTests COMMAND RackModelTests)

    add_executable(RackEngineTests tests/RackEngineTests.cpp src/RackEngine.cpp)
    target_include_directories(RackEngineTests PRIVATE src tests)
    target_link_options(RackEngineTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME RackEngineTests COMMAND RackEngineTests)
    add_executable(RackLaunchTests tests/RackLaunchTests.cpp src/RackEngine.cpp)
    target_include_directories(RackLaunchTests PRIVATE src)
    target_link_options(RackLaunchTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:67108864>")
    add_test(NAME RackLaunchTests COMMAND RackLaunchTests)

    add_executable(StockEffectsTests tests/StockEffectsTests.cpp)
    target_include_directories(StockEffectsTests PRIVATE src)
    target_compile_definitions(StockEffectsTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(StockEffectsTests PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads)
    add_test(NAME StockEffectsTests COMMAND StockEffectsTests)
    set_tests_properties(StockEffectsTests PROPERTIES TIMEOUT 300)

    add_executable(StockDevicesTests tests/StockDevicesTests.cpp)
    target_include_directories(StockDevicesTests PRIVATE src)
    target_compile_definitions(StockDevicesTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(StockDevicesTests PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads)
    add_test(NAME StockDevicesTests COMMAND StockDevicesTests)
    set_tests_properties(StockDevicesTests PROPERTIES TIMEOUT 600)

    add_executable(ExternalDeviceTests tests/ExternalDeviceTests.cpp)
    target_include_directories(ExternalDeviceTests PRIVATE src)
    target_compile_definitions(ExternalDeviceTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ExternalDeviceTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra Threads::Threads)
    add_test(NAME ExternalDeviceTests COMMAND ExternalDeviceTests)
    set_tests_properties(ExternalDeviceTests PROPERTIES TIMEOUT 300)
endif()

if(BUILD_TESTING)
    add_executable(LongRecordingTests tests/LongRecordingTests.cpp)
    target_include_directories(LongRecordingTests PRIVATE src)
    target_compile_definitions(LongRecordingTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(LongRecordingTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats Threads::Threads)
    add_test(NAME LongRecordingTests COMMAND LongRecordingTests)
    set_tests_properties(LongRecordingTests PROPERTIES TIMEOUT 90)
    add_executable(SignalsmithWarpTests tests/SignalsmithWarpTests.cpp)
    target_include_directories(SignalsmithWarpTests PRIVATE src)
    target_compile_definitions(SignalsmithWarpTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(SignalsmithWarpTests PRIVATE juce::juce_audio_formats Threads::Threads)
    add_test(NAME SignalsmithWarpTests COMMAND SignalsmithWarpTests)
    set_tests_properties(SignalsmithWarpTests PROPERTIES TIMEOUT 300)
    add_executable(StreamWindowTests tests/StreamWindowTests.cpp)
    target_include_directories(StreamWindowTests PRIVATE src)
    target_link_libraries(StreamWindowTests PRIVATE Threads::Threads)
    add_test(NAME StreamWindowTests COMMAND StreamWindowTests)
    set_tests_properties(StreamWindowTests PROPERTIES TIMEOUT 300)
    add_executable(LiveStretchTests tests/LiveStretchTests.cpp)
    target_include_directories(LiveStretchTests PRIVATE src)
    target_link_libraries(LiveStretchTests PRIVATE Threads::Threads)
    add_test(NAME LiveStretchTests COMMAND LiveStretchTests)
    set_tests_properties(LiveStretchTests PROPERTIES TIMEOUT 300)
    add_executable(LongTempoWarpTests tests/LongTempoWarpTests.cpp)
    target_include_directories(LongTempoWarpTests PRIVATE src)
    target_compile_definitions(LongTempoWarpTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(LongTempoWarpTests PRIVATE juce::juce_audio_formats Threads::Threads)
    add_test(NAME LongTempoWarpTests COMMAND LongTempoWarpTests)
    set_tests_properties(LongTempoWarpTests PROPERTIES TIMEOUT 90)

    add_executable(SampleTempoDetectTests tests/SampleTempoDetectTests.cpp)
    target_include_directories(SampleTempoDetectTests PRIVATE src)
    target_compile_definitions(SampleTempoDetectTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(SampleTempoDetectTests PRIVATE juce::juce_audio_formats Threads::Threads)
    add_test(NAME SampleTempoDetectTests COMMAND SampleTempoDetectTests)
    set_tests_properties(SampleTempoDetectTests PROPERTIES TIMEOUT 90)

    add_executable(AudioGrooveExtractTests tests/AudioGrooveExtractTests.cpp)
    target_include_directories(AudioGrooveExtractTests PRIVATE src)
    target_compile_definitions(AudioGrooveExtractTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(AudioGrooveExtractTests PRIVATE juce::juce_audio_formats Threads::Threads)
    add_test(NAME AudioGrooveExtractTests COMMAND AudioGrooveExtractTests)
    set_tests_properties(AudioGrooveExtractTests PROPERTIES TIMEOUT 90)

    add_executable(SampleKeyDetectTests tests/SampleKeyDetectTests.cpp)
    target_include_directories(SampleKeyDetectTests PRIVATE src)
    target_compile_definitions(SampleKeyDetectTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(SampleKeyDetectTests PRIVATE juce::juce_audio_formats Threads::Threads)
    add_test(NAME SampleKeyDetectTests COMMAND SampleKeyDetectTests)
    set_tests_properties(SampleKeyDetectTests PROPERTIES TIMEOUT 120)
endif()

if(BUILD_TESTING)
    add_executable(StreamingAudioRingTests tests/StreamingAudioRingTests.cpp)
    target_include_directories(StreamingAudioRingTests PRIVATE src)
    target_link_libraries(StreamingAudioRingTests PRIVATE Threads::Threads)
    add_test(NAME StreamingAudioRingTests COMMAND StreamingAudioRingTests)
    set_tests_properties(StreamingAudioRingTests PROPERTIES TIMEOUT 30)

    add_executable(RepresentativeProjectTests tests/RepresentativeProjectTests.cpp)
    target_include_directories(RepresentativeProjectTests PRIVATE src)
    target_compile_definitions(RepresentativeProjectTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(RepresentativeProjectTests PRIVATE juce::juce_audio_formats)
    add_test(NAME RepresentativeProjectTests COMMAND RepresentativeProjectTests "${CMAKE_CURRENT_SOURCE_DIR}/examples")
    set_tests_properties(RepresentativeProjectTests PROPERTIES TIMEOUT 30)
    # QA-01: the reference projects opened, exported, played live, saved and reopened, and looped for minutes.
    add_executable(ReferenceProjectRegressionTests tests/ReferenceProjectRegressionTests.cpp)
    target_include_directories(ReferenceProjectRegressionTests PRIVATE src)
    target_compile_definitions(ReferenceProjectRegressionTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(ReferenceProjectRegressionTests PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_devices
        juce::juce_audio_formats juce::juce_audio_basics)
    target_link_options(ReferenceProjectRegressionTests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
    add_test(NAME ReferenceProjectRegressionTests COMMAND ReferenceProjectRegressionTests "${CMAKE_CURRENT_SOURCE_DIR}/examples")
    set_tests_properties(ReferenceProjectRegressionTests PROPERTIES TIMEOUT 600)
endif()


if(BUILD_TESTING)
    add_executable(DiskAudioStreamTests tests/DiskAudioStreamTests.cpp)
    target_include_directories(DiskAudioStreamTests PRIVATE src)
    target_link_libraries(DiskAudioStreamTests PRIVATE Threads::Threads)
    add_test(NAME DiskAudioStreamTests COMMAND DiskAudioStreamTests)
    set_tests_properties(DiskAudioStreamTests PROPERTIES TIMEOUT 60)

    add_executable(DiskAudioFileTests tests/DiskAudioFileTests.cpp)
    target_include_directories(DiskAudioFileTests PRIVATE src)
    target_compile_definitions(DiskAudioFileTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(DiskAudioFileTests PRIVATE juce::juce_audio_formats Threads::Threads)
    add_test(NAME DiskAudioFileTests COMMAND DiskAudioFileTests)
    set_tests_properties(DiskAudioFileTests PROPERTIES TIMEOUT 30)

    add_executable(StreamedSessionPlaybackTests tests/StreamedSessionPlaybackTests.cpp)
    target_include_directories(StreamedSessionPlaybackTests PRIVATE src)
    target_link_libraries(StreamedSessionPlaybackTests PRIVATE Threads::Threads)
    add_test(NAME StreamedSessionPlaybackTests COMMAND StreamedSessionPlaybackTests)
    set_tests_properties(StreamedSessionPlaybackTests PROPERTIES TIMEOUT 30)
endif()


if(BUILD_TESTING)
    add_executable(WaveformCacheTests tests/WaveformCacheTests.cpp)
    target_include_directories(WaveformCacheTests PRIVATE src)
    target_compile_definitions(WaveformCacheTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(WaveformCacheTests PRIVATE juce::juce_audio_formats)
    add_test(NAME WaveformCacheTests COMMAND WaveformCacheTests)
    set_tests_properties(WaveformCacheTests PROPERTIES TIMEOUT 30)
endif()

if(BUILD_TESTING)
    add_executable(DeterministicStreamedExportTests tests/DeterministicStreamedExportTests.cpp)
    target_include_directories(DeterministicStreamedExportTests PRIVATE src)
    target_compile_definitions(DeterministicStreamedExportTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(DeterministicStreamedExportTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_formats)
    add_test(NAME DeterministicStreamedExportTests COMMAND DeterministicStreamedExportTests)
    set_tests_properties(DeterministicStreamedExportTests PROPERTIES TIMEOUT 360)   # 162 s in a Debug build on CI runners
endif()

if(BUILD_TESTING)
    add_executable(StarterPackTests tests/StarterPackTests.cpp)
    target_include_directories(StarterPackTests PRIVATE src)
    target_compile_definitions(StarterPackTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ALIEN_STARTER_PACK_DIR="${ALIEN_STARTER_PACK}")
    target_link_libraries(StarterPackTests PRIVATE juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME StarterPackTests COMMAND StarterPackTests)
    set_tests_properties(StarterPackTests PROPERTIES TIMEOUT 60)
    add_executable(SysExLibraryTests tests/SysExLibraryTests.cpp)
    target_include_directories(SysExLibraryTests PRIVATE src)
    target_compile_definitions(SysExLibraryTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(SysExLibraryTests PRIVATE juce::juce_core)
    add_test(NAME SysExLibraryTests COMMAND SysExLibraryTests)
    set_tests_properties(SysExLibraryTests PROPERTIES TIMEOUT 60)

    add_executable(MidiClipImportTests tests/MidiClipImportTests.cpp)
    target_include_directories(MidiClipImportTests PRIVATE src)
    target_compile_definitions(MidiClipImportTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ALIEN_STARTER_PACK_DIR="${ALIEN_STARTER_PACK}")
    target_link_libraries(MidiClipImportTests PRIVATE juce::juce_gui_basics juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME MidiClipImportTests COMMAND MidiClipImportTests)
    set_tests_properties(MidiClipImportTests PROPERTIES TIMEOUT 60)

    add_executable(MidiClipExportTests tests/MidiClipExportTests.cpp)
    target_include_directories(MidiClipExportTests PRIVATE src)
    target_compile_definitions(MidiClipExportTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(MidiClipExportTests PRIVATE juce::juce_gui_basics juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME MidiClipExportTests COMMAND MidiClipExportTests)
    set_tests_properties(MidiClipExportTests PROPERTIES TIMEOUT 60)

    add_executable(MusicXmlClipTests tests/MusicXmlClipTests.cpp)
    target_include_directories(MusicXmlClipTests PRIVATE src)
    target_compile_definitions(MusicXmlClipTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(MusicXmlClipTests PRIVATE juce::juce_gui_basics juce::juce_audio_formats juce::juce_audio_basics)
    add_test(NAME MusicXmlClipTests COMMAND MusicXmlClipTests)
    set_tests_properties(MusicXmlClipTests PROPERTIES TIMEOUT 60)

    add_executable(MidiCaptureTests tests/MidiCaptureTests.cpp)
    target_include_directories(MidiCaptureTests PRIVATE src)
    target_compile_definitions(MidiCaptureTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(MidiCaptureTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices juce::juce_audio_basics)
    add_test(NAME MidiCaptureTests COMMAND MidiCaptureTests)
    set_tests_properties(MidiCaptureTests PROPERTIES TIMEOUT 120)
endif()

if(BUILD_TESTING)
    add_executable(AutomationTests tests/AutomationTests.cpp)
    target_include_directories(AutomationTests PRIVATE src)
    # TrackMixer.h holds a MidiOutputTarget (juce::String) since the MIDI output work.
    target_compile_definitions(AutomationTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(AutomationTests PRIVATE juce::juce_core)
    add_test(NAME AutomationTests COMMAND AutomationTests)
    add_executable(HelpDocumentsTests tests/HelpDocumentsTests.cpp)
    target_include_directories(HelpDocumentsTests PRIVATE src)
    target_compile_definitions(HelpDocumentsTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
        ALIEN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(HelpDocumentsTests PRIVATE juce::juce_core)
    add_test(NAME HelpDocumentsTests COMMAND HelpDocumentsTests)
    # EXT-01: the JavaScript host alone. juce_core is linked for the modules' include path, where QuickJS is.
    add_executable(ScriptHostTests tests/ScriptHostTests.cpp src/ScriptHost.cpp)
    target_include_directories(ScriptHostTests PRIVATE src)
    target_compile_definitions(ScriptHostTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(ScriptHostTests PRIVATE juce::juce_core)
    add_test(NAME ScriptHostTests COMMAND ScriptHostTests)
    set_tests_properties(ScriptHostTests PROPERTIES TIMEOUT 60)
    add_executable(ParameterAutomationTests tests/ParameterAutomationTests.cpp)
    target_include_directories(ParameterAutomationTests PRIVATE src)
    add_test(NAME ParameterAutomationTests COMMAND ParameterAutomationTests)
endif()

if(BUILD_TESTING)
    # Developer diagnostic; no audio engine/device is constructed and no limits change.
    add_executable(TrackCapacityReport tools/TrackCapacityReport.cpp)
    target_include_directories(TrackCapacityReport PRIVATE src)
endif()

# Build speed. JUCE's modules are source libraries: every executable that links one compiles its own
# copy of the module's code, so a Release build compiled JUCE once per test executable (most of a
# 4-hour CI build). The test executables now share one copy, AlienJuceShared, compiled once per
# configuration with the settings the tests use. Its interface hands each test the same include
# paths and definitions the modules gave it, without their sources.
#
# Left alone, with their own copy: targets made by juce_add_* (the app, tools, test plugin), and
# targets built with VST3 hosting (JUCE_PLUGINHOST_VST3 changes how JUCE itself compiles).
# Set ALIEN_SHARED_JUCE=OFF to build every test with its own copy, as before.
option(ALIEN_SHARED_JUCE "Compile JUCE once for all test executables" ON)
if(BUILD_TESTING AND ALIEN_SHARED_JUCE)
    add_library(AlienJuceShared STATIC)
    target_link_libraries(AlienJuceShared PRIVATE
        juce::juce_audio_basics juce::juce_audio_devices juce::juce_audio_formats juce::juce_audio_processors
        juce::juce_audio_utils juce::juce_gui_basics juce::juce_gui_extra juce::juce_osc juce::juce_dsp juce::juce_cryptography)
    target_compile_definitions(AlienJuceShared
        PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        INTERFACE $<TARGET_PROPERTY:AlienJuceShared,COMPILE_DEFINITIONS>)
    target_include_directories(AlienJuceShared INTERFACE $<TARGET_PROPERTY:AlienJuceShared,INCLUDE_DIRECTORIES>)
    target_compile_options(AlienJuceShared INTERFACE $<TARGET_PROPERTY:AlienJuceShared,COMPILE_OPTIONS>)
    target_link_libraries(AlienJuceShared INTERFACE Threads::Threads ${CMAKE_DL_LIBS})

    get_property(alien_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    set(alien_shared_count 0)
    foreach(target IN LISTS alien_targets)
        get_target_property(type ${target} TYPE)
        get_target_property(juce_made ${target} JUCE_PRODUCT_NAME)
        get_target_property(definitions ${target} COMPILE_DEFINITIONS)
        get_target_property(libraries ${target} LINK_LIBRARIES)
        if(NOT type STREQUAL "EXECUTABLE" OR juce_made OR NOT libraries)
            continue()
        endif()
        if(definitions AND "${definitions}" MATCHES "JUCE_PLUGINHOST_VST3")
            continue()
        endif()
        set(kept ${libraries})
        list(FILTER kept EXCLUDE REGEX "^juce::juce_")
        if(kept STREQUAL libraries)
            continue()   # links no JUCE module
        endif()
        set_property(TARGET ${target} PROPERTY LINK_LIBRARIES ${kept} AlienJuceShared)
        set_property(TARGET ${target} PROPERTY ALIEN_SHARED_JUCE_USER TRUE)
        math(EXPR alien_shared_count "${alien_shared_count} + 1")
    endforeach()
    message(STATUS "AlienJuceShared: ${alien_shared_count} test executables share one compiled JUCE")

    # Code moved out of headers into .cpp files, compiled once into a library for the test executables
    # that share AlienJuceShared (same JUCE settings, so one compiled copy is valid for all of them).
    add_library(AlienCore STATIC src/ProjectController.cpp src/ToneEngine.cpp src/RackEngine.cpp src/SessionProject.cpp src/AssistantKeyStore.cpp ${ALIEN_COMMAND_SOURCES} ${ALIEN_SCRIPT_SOURCES})
    target_include_directories(AlienCore PUBLIC src)
    target_link_libraries(AlienCore PUBLIC AlienJuceShared Ableton::Link)
endif()

# Test executables whose sources include ProjectController.h (directly or through another header), so
# they need the compiled controller and command implementations. With shared JUCE
# they link AlienCore; otherwise each builds those sources with its own JUCE settings.
if(BUILD_TESTING)
    set(ALIEN_PROJECT_CONTROLLER_TESTS ManualScreenshots
        AccessibleCanvasTests WorkspaceLayoutTests
        ChannelRackViewTests CommandEngineTests FlexibleReturnTests GroupBusTests MemoryPeakTests
        MidiRecordingTests MixerRoutingTests PianoRollMultiClipTests PluginAutomationPlaybackTests ProjectControllerTests
        RackPluginInstrumentTests RackProjectTests ProjectChangesTests CoordinatorTests SessionViewTests SidechainTests SongRecordingTests StepSequencerViewTests
        StockPresetTests TimelineViewTests TrackCapacityTests ReferenceProjectRegressionTests)
    foreach(target IN LISTS ALIEN_PROJECT_CONTROLLER_TESTS)
        if(NOT TARGET ${target})
            continue()
        endif()
        get_target_property(shared ${target} ALIEN_SHARED_JUCE_USER)
        if(shared)
            set_property(TARGET ${target} APPEND PROPERTY LINK_LIBRARIES AlienCore)
        else()
            target_sources(${target} PRIVATE src/ProjectController.cpp ${ALIEN_COMMAND_SOURCES})
            if(target STREQUAL "CommandEngineTests" OR target STREQUAL "MixerRoutingTests" OR target STREQUAL "StockPresetTests")
                target_sources(${target} PRIVATE ${ALIEN_SCRIPT_SOURCES})
            endif()
        endif()
    endforeach()
endif()

# Test executables whose sources include ToneEngine.h (directly or through another header), so they need the
# engines' compiled methods (src/ToneEngine.cpp, src/RackEngine.cpp and src/SessionProject.cpp, which ToneEngine.h
# includes), and those that include only SessionProject.h, which need src/SessionProject.cpp.
# With shared JUCE they link AlienCore; otherwise each builds what it needs.
# A new test that fails to link with undefined ToneEngine, RackPlayer or SessionProject functions belongs in one of these lists.
if(BUILD_TESTING)
    set(ALIEN_TONE_ENGINE_TESTS ManualScreenshots
        AccessibleCanvasTests WorkspaceLayoutTests
        ArrangementTests AudioToolsTests ChannelRackViewTests CommandEngineTests DeterministicStreamedExportTests ExportFormatTests ExternalDeviceTests
        FlexibleReturnTests GroupBusTests LongRecordingTests MemoryPeakTests MidiCaptureTests MidiRecordingTests
        MixerRoutingTests PianoRollKeyboardTests PianoRollMultiClipTests PluginAutomationPlaybackTests PluginExportParityTests
        PluginRuntimeTests ProjectControllerTests RackIntegrationTests SandboxAraExportTests RackPluginInstrumentTests RackProjectTests
        ProjectChangesTests CoordinatorTests SessionViewTests SidechainTests SongRecordingTests StepSequencerViewTests TimelinePlaybackTests TimelineViewTests ToneEngineTests
        StockPresetTests TrackCapacityTests ReferenceProjectRegressionTests)
    set(ALIEN_SESSION_PROJECT_TESTS
        AbletonExportTests AbletonImportTests DawProjectExportTests DawProjectTests FlStudioExportTests FlStudioImportTests ForeignProjectTests PianoRollGhostNotesTests ProjectMergeTests QaDamagedInputTests RepresentativeProjectTests SessionProjectTests StockDevicesTests StockEffectsTests)
    foreach(target IN LISTS ALIEN_TONE_ENGINE_TESTS ALIEN_SESSION_PROJECT_TESTS)
        if(NOT TARGET ${target})
            continue()
        endif()
        # LIVE-04: an engine is bigger with 512 track slots, and tests keep one on the stack. 8 MB as the app, unless a target asks for more.
        get_target_property(options ${target} LINK_OPTIONS)
        if(NOT "${options}" MATCHES "/STACK:")
            target_link_options(${target} PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
        endif()
        get_target_property(shared ${target} ALIEN_SHARED_JUCE_USER)
        if(shared)
            get_target_property(libraries ${target} LINK_LIBRARIES)
            if(NOT "AlienCore" IN_LIST libraries)
                set_property(TARGET ${target} APPEND PROPERTY LINK_LIBRARIES AlienCore)
            endif()
        elseif(target IN_LIST ALIEN_TONE_ENGINE_TESTS)
            target_sources(${target} PRIVATE src/ToneEngine.cpp src/RackEngine.cpp src/SessionProject.cpp)
        else()
            target_sources(${target} PRIVATE src/SessionProject.cpp)
        endif()
    endforeach()
    # INTEL-01: its dialog test reaches the assistant's key store. AlienCore has it for shared-JUCE builds.
    if(TARGET ProjectControllerTests AND NOT ALIEN_SHARED_JUCE)
        target_sources(ProjectControllerTests PRIVATE src/AssistantKeyStore.cpp)
    endif()
endif()

# Timestamped MPE curves enlarge note snapshots; Debug test frames that keep several clips/editors need
# a larger Windows stack even though audio-thread storage remains fixed-size and allocation-free.
if(BUILD_TESTING)
    foreach(target IN ITEMS PianoRollSequenceTests PianoRollProcessingTests PianoRollProgressionTests
            PianoRollClipboardTests PianoRollTransposeTests PianoRollSplitTests TypingPianoFocusTests
            MidiRecordingTests ProjectMergeTests SessionProjectTests ToneEngineTests RackIntegrationTests RackPluginInstrumentTests
            SidechainTests PianoRollMultiClipTests)
        if(TARGET ${target})
            target_link_options(${target} PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:8388608>")
        endif()
    endforeach()
endif()

# Compile-memory limit for CI. Each test that includes ProjectController.h needs about 4-6 GB to compile
# in Release, and three of them at once ran the 16 GB GitHub runner out of memory (C1002 "compiler is
# out of heap space"). Setting ALIEN_HEAVY_TEST_LANES=N chains these tests into N build-order lanes, so
# at most N of them compile at the same time whatever --parallel is; other targets still build
# alongside. It only orders the build: nothing is linked differently and every test still runs.
# 0 (the default) leaves the order alone, so building one test locally doesn't build the others first.
set(ALIEN_HEAVY_TEST_LANES 0 CACHE STRING "At most this many ProjectController tests compile at once (0 = no limit)")
if(BUILD_TESTING AND ALIEN_HEAVY_TEST_LANES GREATER 0)
    set(alien_heavy_tests
        AccessibleCanvasTests WorkspaceLayoutTests
        ChannelRackViewTests CommandEngineTests FlexibleReturnTests GroupBusTests MemoryPeakTests
        MidiRecordingTests MixerRoutingTests PianoRollMultiClipTests PluginAutomationPlaybackTests ProjectControllerTests
        RackPluginInstrumentTests RackProjectTests ProjectChangesTests CoordinatorTests SessionViewTests SidechainTests SongRecordingTests StepSequencerViewTests
        TimelineViewTests TrackCapacityTests ReferenceProjectRegressionTests)
    set(alien_lane 0)
    set(alien_chained 0)
    foreach(target IN LISTS alien_heavy_tests)
        if(NOT TARGET ${target})
            continue()
        endif()
        if(DEFINED alien_lane_last_${alien_lane})
            add_dependencies(${target} ${alien_lane_last_${alien_lane}})
        endif()
        set(alien_lane_last_${alien_lane} ${target})
        math(EXPR alien_chained "${alien_chained} + 1")
        math(EXPR alien_lane "(${alien_lane} + 1) % ${ALIEN_HEAVY_TEST_LANES}")
    endforeach()
    message(STATUS "Heavy tests: ${alien_chained} chained into ${ALIEN_HEAVY_TEST_LANES} build lanes")
endif()

# Windows Release CI builds these groups on separate runners. Use the CTest
# registration as the source of truth so new suites automatically join a group.
option(ALIEN_WINDOWS_RELEASE_CI_GROUPS "Generate separate Windows Release CI build and test groups" OFF)
if(ALIEN_WINDOWS_RELEASE_CI_GROUPS)
    if(NOT WIN32 OR NOT BUILD_TESTING)
        message(FATAL_ERROR "ALIEN_WINDOWS_RELEASE_CI_GROUPS requires Windows and BUILD_TESTING")
    endif()
    add_custom_target(ReleaseAppChecks DEPENDS AlienStudio AlienDeviceTiming AlienPluginCheck AlienPluginWorker TrackCapacityReport)
    add_custom_target(ReleaseTestGroupA)
    add_custom_target(ReleaseTestGroupB)
    # The largest suites are distributed using timings from the serial Release build.
    set(release_group_a CommandEngineTests TimelineViewTests ChannelRackViewTests
        ProjectControllerTests SidechainTests RackProjectTests MemoryPeakTests
        TrackCapacityTests SessionViewTests)
    # These CTest entries run scripts and have no same-named build targets.
    set(release_script_tests BrandingAssets DjInstallerScript JuceWasapiPatch)
    get_property(release_tests DIRECTORY PROPERTY TESTS)
    foreach(test_name IN LISTS release_group_a)
        if(NOT test_name IN_LIST release_tests)
            message(FATAL_ERROR "Release group A references unregistered test ${test_name}")
        endif()
    endforeach()
    foreach(test_name IN LISTS release_tests)
        if(test_name IN_LIST release_script_tests)
            set(release_group ReleaseAppChecks)
        elseif(test_name IN_LIST release_group_a)
            set(release_group ReleaseTestGroupA)
        else()
            set(release_group ReleaseTestGroupB)
        endif()
        if(NOT test_name IN_LIST release_script_tests)
            if(NOT TARGET ${test_name})
                message(FATAL_ERROR "Release CI needs a build target mapping for ${test_name}")
            endif()
            add_dependencies(${release_group} ${test_name})
        endif()
        set_property(TEST ${test_name} APPEND PROPERTY LABELS ${release_group})
    endforeach()
endif()
