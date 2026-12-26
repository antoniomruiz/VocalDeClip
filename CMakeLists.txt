cmake_minimum_required(VERSION 3.22)
project(VocalDeClip VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)

add_executable(declip_tests tests/test_engine.cpp)
enable_testing()
add_test(NAME DeclipDSP COMMAND declip_tests)
# Assertions must remain active in release CI tests.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(declip_tests PRIVATE -UNDEBUG)
endif()

if(APPLE)
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.18-security
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
  juce_add_plugin(VocalDeClip
    COMPANY_NAME "Vocal Tools"
    BUNDLE_ID "com.vocaltools.vocaldeclip"
    PLUGIN_MANUFACTURER_CODE Vctl
    PLUGIN_CODE Vdcl
    FORMATS AU
    AU_MAIN_TYPE kAudioUnitType_Effect
    PRODUCT_NAME "Vocal DeClip"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
  )
  target_sources(VocalDeClip PRIVATE src/PluginProcessor.cpp src/DeclipEngine.h)
  target_compile_definitions(VocalDeClip PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(VocalDeClip PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
