cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Version minima de macOS")
project(NocturneSampler VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(JUCE)

juce_add_plugin(NocturneSampler
    PRODUCT_NAME "Nocturne Sampler"
    COMPANY_NAME "Nocturne Audio"
    BUNDLE_ID com.nocturneaudio.sampler
    PLUGIN_MANUFACTURER_CODE Noct
    PLUGIN_CODE Nsmp
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    VST3_CATEGORIES Instrument Sampler
    FORMATS AU VST3 Standalone
    COPY_PLUGIN_AFTER_BUILD TRUE)

target_sources(NocturneSampler PRIVATE
    Source/Engine.cpp
    Source/Loader.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(NocturneSampler PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(NocturneSampler
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

juce_add_console_app(EngineTests)
target_sources(EngineTests PRIVATE Tests/EngineTests.cpp Source/Engine.cpp Source/Loader.cpp)
target_compile_definitions(EngineTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(EngineTests
    PRIVATE juce::juce_audio_basics juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
