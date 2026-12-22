cmake_minimum_required(VERSION 3.24)

project(AkiTilt VERSION 2.0.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(libs/JUCE)

juce_add_binary_data(AkiTiltAssets
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        Assets/fonts/PJS-Regular.ttf
        Assets/fonts/PJS-Medium.ttf
        Assets/fonts/PJS-SemiBold.ttf
        Assets/fonts/PJS-Bold.ttf
        Assets/fonts/Fraunces72-SemiBold.ttf
        Assets/fonts/PlexMono-Regular.ttf
        Assets/fonts/PlexMono-Medium.ttf
        Assets/fonts/PlexMono-SemiBold.ttf)

# macOS additionally builds the AudioUnit.
if (APPLE)
    set(AKITILT_FORMATS VST3 AU Standalone)
else()
    set(AKITILT_FORMATS VST3 Standalone)
endif()

juce_add_plugin(AkiTilt
    PRODUCT_NAME "AkiTilt"
    COMPANY_NAME "Akiro"
    COMPANY_WEBSITE "https://akiromusic.github.io/AkiTilt/"
    BUNDLE_ID "com.akiro.akitilt"
    PLUGIN_MANUFACTURER_CODE Akr0
    PLUGIN_CODE Aktl
    FORMATS ${AKITILT_FORMATS}
    VST3_CATEGORIES Fx
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(AkiTilt PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/UI/AkiLookAndFeel.cpp
    Source/UI/XYPad.cpp
    Source/DSP/FormantShifterEngine.cpp)

target_include_directories(AkiTilt PRIVATE Source)

target_compile_definitions(AkiTilt PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(AkiTilt
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        AkiTiltAssets
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Keep a ready-to-test copy of the binaries in <root>/release. macOS targets
# are bundles (.vst3/.component/.app): TARGET_BUNDLE_DIR is the thing to
# copy, into a named destination (copy_directory copies a directory's
# CONTENTS). On macOS the copy must NOT run in POST_BUILD: under the Xcode
# generator POST_BUILD executes before the CodeSign phase, so a POST_BUILD
# copy would ship unsigned bundles (see JUCEUtils.cmake's note). A separate
# custom target depending on the bundles runs after each one is fully built
# and signed. A copy line is only written for a target that exists.
if (APPLE)
    set(AKITILT_RELEASE_DEPS AkiTilt_VST3)
    set(AKITILT_RELEASE_CMDS
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/release
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            $<TARGET_BUNDLE_DIR:AkiTilt_VST3> ${CMAKE_SOURCE_DIR}/release/AkiTilt.vst3)
    if (TARGET AkiTilt_AU)
        list(APPEND AKITILT_RELEASE_DEPS AkiTilt_AU)
        list(APPEND AKITILT_RELEASE_CMDS
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                $<TARGET_BUNDLE_DIR:AkiTilt_AU> ${CMAKE_SOURCE_DIR}/release/AkiTilt.component)
    endif()
    if (TARGET AkiTilt_Standalone)
        list(APPEND AKITILT_RELEASE_DEPS AkiTilt_Standalone)
        list(APPEND AKITILT_RELEASE_CMDS
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                $<TARGET_BUNDLE_DIR:AkiTilt_Standalone> ${CMAKE_SOURCE_DIR}/release/AkiTilt.app)
    endif()
    add_custom_target(AkiTiltReleaseCopy ALL
        ${AKITILT_RELEASE_CMDS}
        DEPENDS ${AKITILT_RELEASE_DEPS})
else()
    add_custom_command(TARGET AkiTilt_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/release
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:AkiTilt_VST3> ${CMAKE_SOURCE_DIR}/release/)
    if (TARGET AkiTilt_Standalone)
        add_custom_command(TARGET AkiTilt_Standalone POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/release
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:AkiTilt_Standalone> ${CMAKE_SOURCE_DIR}/release/)
    endif()
endif()

juce_add_console_app(AkiTiltTests PRODUCT_NAME "AkiTiltTests")

# Three suites: DSP engine, processor (processBlock, state round-trips, factory
# presets) and GUI. The GUI cases construct the real editor, check its layout
# at the default/minimum/maximum window sizes and rasterise it offscreen —
# compiling the editor is not the same as opening it, and before this suite a
# layout regression could not fail CI.
target_sources(AkiTiltTests PRIVATE
    Tests/EngineTests.cpp
    Tests/ProcessorTests.cpp
    Tests/GuiTests.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/UI/AkiLookAndFeel.cpp
    Source/UI/XYPad.cpp
    Source/DSP/FormantShifterEngine.cpp)

target_include_directories(AkiTiltTests PRIVATE Source)

target_compile_definitions(AkiTiltTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

target_link_libraries(AkiTiltTests
    PRIVATE
        juce::juce_dsp
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_basics
        AkiTiltAssets
        juce::juce_audio_basics
        juce::juce_core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
