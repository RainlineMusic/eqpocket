cmake_minimum_required(VERSION 3.22)
project(EQPocket VERSION 0.1.0 LANGUAGES C CXX)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.6 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(EQPocket
 COMPANY_NAME "Rainline Music"
 BUNDLE_ID com.rainlinemusic.eqpocket
 PLUGIN_MANUFACTURER_CODE RnLm
 PLUGIN_CODE EqPk
 FORMATS VST3 AU
 VST3_CATEGORIES Fx EQ
 PRODUCT_NAME "EQ Pocket")
target_sources(EQPocket PRIVATE Plugin.cpp)
target_compile_features(EQPocket PRIVATE cxx_std_17)
target_compile_definitions(EQPocket PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(EQPocket PRIVATE juce::juce_audio_processors juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
