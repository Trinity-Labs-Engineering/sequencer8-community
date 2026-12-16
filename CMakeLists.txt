cmake_minimum_required(VERSION 3.22)

project(sequencer8 VERSION 0.1.0 LANGUAGES C CXX)

option(SEQUENCER8_BUILD_PLUGIN "Build the JUCE plug-in and standalone JACK client" ON)
option(SEQUENCER8_BUILD_TESTS "Build sequencer8 tests" ON)
set(JUCE_SOURCE_DIR "" CACHE PATH "Path to a JUCE source checkout")
set(SEQUENCER8_PLUGIN_FORMATS "Standalone;LV2;VST3" CACHE STRING
    "JUCE formats to build for sequencer8")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(sequencer8_core STATIC src/SequencerEngine.cpp src/SequencerEngine.h)
target_include_directories(sequencer8_core PUBLIC src)
target_compile_features(sequencer8_core PUBLIC cxx_std_20)
set_target_properties(sequencer8_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(SEQUENCER8_BUILD_PLUGIN)
    if(JUCE_SOURCE_DIR AND EXISTS "${JUCE_SOURCE_DIR}/CMakeLists.txt")
        add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
    elseif(DEFINED ENV{JUCE_SOURCE_DIR} AND EXISTS "$ENV{JUCE_SOURCE_DIR}/CMakeLists.txt")
        add_subdirectory("$ENV{JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(juce
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 4f43011b96eb0636104cb3e433894cda98243626
        )
        FetchContent_MakeAvailable(juce)
    endif()

    juce_add_plugin(sequencer8
        COMPANY_NAME "Trinity Labs"
        BUNDLE_ID "uk.co.trinity-labs.sequencer8"
        PLUGIN_MANUFACTURER_CODE TrLb
        PLUGIN_CODE Sq08
        PRODUCT_NAME "sequencer8"
        DESCRIPTION "Eight-lane MIDI sample sequencer"
        LV2URI "https://trinity-labs.co.uk/plugins/sequencer8"
        FORMATS ${SEQUENCER8_PLUGIN_FORMATS}
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
    )
    target_sources(sequencer8 PRIVATE src/PluginProcessor.cpp src/PluginProcessor.h)
    target_sources(sequencer8_Standalone PRIVATE src/StandaloneApp.cpp)
    target_link_libraries(sequencer8 PRIVATE
        sequencer8_core
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_osc
        PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
    )
    target_compile_definitions(sequencer8 PUBLIC
        JUCE_ALSA=1
        JUCE_JACK=1
        JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
    )
endif()

if(SEQUENCER8_BUILD_TESTS)
    enable_testing()
    add_executable(sequencer8_tests tests/SequencerEngineTests.cpp)
    target_link_libraries(sequencer8_tests PRIVATE sequencer8_core)
    add_test(NAME sequencer8_core COMMAND sequencer8_tests)
endif()
