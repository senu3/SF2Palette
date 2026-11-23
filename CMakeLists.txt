# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.24)
project(SoundFontMCP VERSION 0.1.0 LANGUAGES C CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8
   OR NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR "SoundFont MCP requires Windows x64 and MSVC.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
FetchContent_Declare(JUCE
    URL https://codeload.github.com/juce-framework/JUCE/zip/refs/tags/8.0.12
    URL_HASH SHA256=91ceb4b54f9cc763884f6285fcfee4372fbe72d33061a339255cee2957e34ad8
    TLS_VERIFY ON
)
FetchContent_Declare(FluidSynth
    URL https://github.com/FluidSynth/fluidsynth/releases/download/v2.4.8/fluidsynth-2.4.8-win10-x64.zip
    URL_HASH SHA256=4a0882a942c42ae94e1d22f9f08664056cf53e11fc2eb79380c323c494a6088c
    TLS_VERIFY ON
    SOURCE_SUBDIR prebuilt
)
FetchContent_MakeAvailable(JUCE FluidSynth)

juce_add_plugin(SoundFontMCP
    COMPANY_NAME "SoundFont MCP"
    BUNDLE_ID org.soundfontmcp.instrument
    PLUGIN_MANUFACTURER_CODE SfMc
    PLUGIN_CODE SfP1
    PRODUCT_NAME "SoundFont MCP"
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Synth
    VST3_AUTO_MANIFEST FALSE
)

target_sources(SoundFontMCP PRIVATE
    plugin/LocalPipe.cpp
    plugin/PerformanceShaper.cpp
    plugin/PluginEditor.cpp
    plugin/PluginProcessor.cpp
    plugin/SoundFontEngine.cpp
)
# Localised MSVC /showIncludes output can be misdecoded by Ninja. Keep
# project class layouts consistent across all translation units in that case.
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
    file(GLOB plugin_headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/plugin/*.h")
    get_target_property(plugin_sources SoundFontMCP SOURCES)
    foreach(source IN LISTS plugin_sources)
        if(source MATCHES "^plugin/.*[.]cpp$")
            set_property(SOURCE "${source}" APPEND PROPERTY OBJECT_DEPENDS "${plugin_headers}")
        endif()
    endforeach()
    set_property(SOURCE tests/PerformanceShaperTests.cpp APPEND PROPERTY
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/plugin/PerformanceShaper.h")
endif()
target_compile_definitions(SoundFontMCP PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 NOMINMAX
)
target_compile_options(SoundFontMCP PRIVATE /utf-8)
target_include_directories(SoundFontMCP SYSTEM PRIVATE "${fluidsynth_SOURCE_DIR}/include")
target_link_libraries(SoundFontMCP PRIVATE
    juce::juce_audio_processors
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# The plug-in opens FluidSynth from inside its bundle.
file(GLOB fluid_runtime_dlls CONFIGURE_DEPENDS "${fluidsynth_SOURCE_DIR}/bin/*.dll")
add_custom_command(TARGET SoundFontMCP_VST3 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${fluid_runtime_dlls} "$<TARGET_FILE_DIR:SoundFontMCP_VST3>"
    VERBATIM
)
juce_enable_vst3_manifest_step(SoundFontMCP)

include(CTest)
if(BUILD_TESTING)
    add_executable(PerformanceShaperTests tests/PerformanceShaperTests.cpp plugin/PerformanceShaper.cpp)
    target_include_directories(PerformanceShaperTests PRIVATE plugin)
    add_test(NAME PerformanceShaperTests COMMAND PerformanceShaperTests)
endif()
