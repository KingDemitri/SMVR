cmake_minimum_required(VERSION 3.22)
project(SMVR VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(SMVR_TESTS "Build the headless test app" OFF)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(SMVR_FORMATS VST3 AU Standalone)
else()
    set(SMVR_FORMATS VST3 Standalone)
endif()

# PLUGIN_CODE and PLUGIN_MANUFACTURER_CODE must never change: saved projects find the plugin by them.
juce_add_plugin(SMVR
    COMPANY_NAME "KingDemitri"
    PRODUCT_NAME "SMVR"
    PLUGIN_MANUFACTURER_CODE Kdmt
    PLUGIN_CODE Smvr
    FORMATS ${SMVR_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx
    AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(SMVR PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp)

target_include_directories(SMVR PRIVATE src)

target_compile_definitions(SMVR PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(SMVR
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# No link-time optimisation on Windows (it crashed FL Studio on UI clicks in other plugins).
if(NOT WIN32)
    target_link_libraries(SMVR PUBLIC juce::juce_recommended_lto_flags)
endif()

if(MSVC)
    # separate .pdb for crash investigation
    target_compile_options(SMVR PRIVATE $<$<CONFIG:Release>:/Zi>)
    target_link_options(SMVR PRIVATE $<$<CONFIG:Release>:/DEBUG /OPT:REF /OPT:ICF>)
endif()

# Offline renderer for the portable engine (no JUCE)
add_executable(smvr_render tools/render.cpp)
if(NOT MSVC)
    target_compile_options(smvr_render PRIVATE -Wall -Wextra -Wshadow -Wfloat-equal -Wswitch-enum)
endif()

if(SMVR_TESTS)
    target_compile_definitions(SMVR PUBLIC JUCE_MODAL_LOOPS_PERMITTED=1)
    add_executable(smvr_tests tests/TestApp.cpp)
    target_include_directories(smvr_tests PRIVATE src ${juce_SOURCE_DIR}/modules)
    target_compile_definitions(smvr_tests PRIVATE
        JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
        JUCE_MODULE_AVAILABLE_juce_core=1
        JUCE_MODULE_AVAILABLE_juce_events=1
        JUCE_MODULE_AVAILABLE_juce_data_structures=1
        JUCE_MODULE_AVAILABLE_juce_graphics=1
        JUCE_MODULE_AVAILABLE_juce_gui_basics=1
        JUCE_MODULE_AVAILABLE_juce_gui_extra=1
        JUCE_MODULE_AVAILABLE_juce_audio_basics=1
        JUCE_MODULE_AVAILABLE_juce_audio_devices=1
        JUCE_MODULE_AVAILABLE_juce_audio_formats=1
        JUCE_MODULE_AVAILABLE_juce_audio_processors=1
        JUCE_MODULE_AVAILABLE_juce_audio_utils=1
        JUCE_MODULE_AVAILABLE_juce_dsp=1
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(smvr_tests PRIVATE SMVR)
    if(UNIX AND NOT APPLE)
        find_package(X11 REQUIRED)
        target_link_libraries(smvr_tests PRIVATE ${X11_LIBRARIES})
        target_include_directories(smvr_tests PRIVATE ${X11_INCLUDE_DIR})
    endif()
endif()
