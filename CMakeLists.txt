cmake_minimum_required(VERSION 3.22)
project(RiserPrism VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(juce)

juce_add_plugin(RiserPrism
    PRODUCT_NAME "Riser Prism"
    COMPANY_NAME "RiserPrism"
    PLUGIN_MANUFACTURER_CODE Rspr
    PLUGIN_CODE Rsp1
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument Synth)

target_sources(RiserPrism PRIVATE Source/RiserPrism.cpp)
target_compile_definitions(RiserPrism PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(RiserPrism
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
