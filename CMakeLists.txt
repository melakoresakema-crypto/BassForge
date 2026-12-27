cmake_minimum_required(VERSION 3.22)
project(BassForge VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "")

option(BASSFORGE_TESTS "Build the offline test" OFF)

# Uses a local JUCE folder if you pass -DJUCE_DIR=..., otherwise downloads it
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                              GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND FORMATS AU)
endif()

juce_add_plugin(BassForge
    PRODUCT_NAME "BassForge"
    COMPANY_NAME "BassForge"
    PLUGIN_MANUFACTURER_CODE Dfrg
    PLUGIN_CODE Bf01
    FORMATS ${FORMATS}
    VST3_CATEGORIES Fx Dynamics EQ
    COPY_PLUGIN_AFTER_BUILD FALSE)

set(SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp)
set(DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)

target_sources(BassForge PRIVATE ${SOURCES})
target_compile_definitions(BassForge PUBLIC ${DEFS})
target_link_libraries(BassForge
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

if(BASSFORGE_TESTS)
    juce_add_console_app(BassForgeTest)
    target_sources(BassForgeTest PRIVATE Tests/Test.cpp ${SOURCES})
    target_compile_definitions(BassForgeTest PRIVATE ${DEFS})
    target_link_libraries(BassForgeTest PRIVATE juce::juce_audio_utils juce::juce_dsp
                                        PUBLIC juce::juce_recommended_config_flags)
endif()
