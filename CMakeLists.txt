cmake_minimum_required(VERSION 3.22)

if(APPLE)
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS deployment version")
    endif()
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target macOS architecture")
    endif()
endif()

project(MultibandChorus VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.6
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(JUCE)

juce_add_plugin(MultibandChorus
    COMPANY_NAME               "CarsonK"
    PRODUCT_NAME               "Multiband Chorus"
    BUNDLE_ID                  "com.carsonk.multibandchorus"
    IS_SYNTH                   FALSE
    NEEDS_MIDI_INPUT           FALSE
    NEEDS_MIDI_OUTPUT          FALSE
    IS_MIDI_EFFECT             FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD    TRUE
    PLUGIN_MANUFACTURER_CODE   Crsk
    PLUGIN_CODE                MbCh
    AU_MAIN_TYPE               kAudioUnitType_Effect
    FORMATS                    AU Standalone
)

target_sources(MultibandChorus
    PRIVATE
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
)

target_compile_definitions(MultibandChorus
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(MultibandChorus
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

if(APPLE)
    add_custom_command(TARGET MultibandChorus_AU POST_BUILD
        COMMAND /usr/bin/xattr -cr "$ENV{HOME}/Library/Audio/Plug-Ins/Components/Multiband Chorus.component"
        COMMAND /usr/bin/codesign --force --deep --sign - "$ENV{HOME}/Library/Audio/Plug-Ins/Components/Multiband Chorus.component"
        COMMENT "Stripping extended attributes and ad-hoc signing installed AU component"
    )
endif()
