cmake_minimum_required(VERSION 3.22)
project(MASTERCHAIN VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# JUCE: usa la cartella indicata con -DJUCE_DIR_LOCAL=..., altrimenti la scarica
if(DEFINED JUCE_DIR_LOCAL)
  add_subdirectory(${JUCE_DIR_LOCAL} JUCE_build)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW ON)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(MASTERCHAIN
  COMPANY_NAME "Erreti"
  BUNDLE_ID "com.erreti.masterchain"
  PLUGIN_MANUFACTURER_CODE Errt
  PLUGIN_CODE Mchn
  FORMATS VST3
  PRODUCT_NAME "MASTERCHAIN"
  VST3_CATEGORIES Fx Mastering Dynamics
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(MasterchainData SOURCES
  BarlowSemiCondensed-Regular.ttf BarlowSemiCondensed-Medium.ttf BarlowSemiCondensed-SemiBold.ttf)

target_sources(MASTERCHAIN PRIVATE PluginProcessor.cpp PluginEditor.cpp ui_panels.cpp)
target_compile_definitions(MASTERCHAIN PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_REPORT_APP_USAGE=0)
target_compile_options(MASTERCHAIN PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-O3 -ffp-contract=fast -Wno-misleading-indentation>)
target_link_libraries(MASTERCHAIN
  PRIVATE MasterchainData juce::juce_audio_utils juce::juce_audio_formats
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
