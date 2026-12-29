# OpenAM-Pulse — Hardware-Level Pulse / Pulse+ Synthesizer Emulator (VST3 / AU / LV2 / CLAP / Standalone)
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PULSE_VERSION LIMIT_COUNT 1)
string(STRIP "${PULSE_VERSION}" PULSE_VERSION)

project(OpenAMPulse VERSION ${PULSE_VERSION} LANGUAGES C CXX)

if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/Zc:lambda>)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    link_libraries(atomic)
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(CTest)
enable_testing()
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/OpenAMSuite.cmake)

# Pure C++17 Dual-MC68HC11E1 hardware emulator + analog DSP core (zero JUCE dependency)
add_library(pulse_core STATIC
    emu/Cpu68hc11.cpp
    emu/PulseBoard.cpp
    dsp/PulseAnalogEngine.cpp)
set_target_properties(pulse_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_include_directories(pulse_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(pulse_core PRIVATE $<$<NOT:$<CONFIG:Debug>>:/O2> /W3)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(pulse_core PRIVATE $<$<NOT:$<CONFIG:Debug>>:/clang:-O3>)
    endif()
else()
    # -iquote prevents the repo VERSION file from shadowing C++ <version> on case-insensitive macOS/APFS
    target_compile_options(pulse_core PUBLIC -iquote ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(pulse_core PRIVATE -O3 -Wall -Wextra)
endif()

option(PULSE_BUILD_TESTS "Build MC68HC11E1 CPU, analog DSP, and hardware ROM tests" ON)
if(PULSE_BUILD_TESTS)
    add_executable(test_68hc11 tests/test_68hc11.cpp)
    target_link_libraries(test_68hc11 PRIVATE pulse_core)
    add_test(NAME pulse_cpu_68hc11 COMMAND test_68hc11)

    add_executable(test_pulse_dsp tests/test_pulse_dsp.cpp)
    target_link_libraries(test_pulse_dsp PRIVATE pulse_core)
    add_test(NAME pulse_analog_dsp COMMAND test_pulse_dsp)

    add_executable(test_pulse_hw tests/test_pulse_hw.cpp)
    target_link_libraries(test_pulse_hw PRIVATE pulse_core)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/roms/pulse_v201.bin" OR EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/roms/pulse.bin")
        add_test(NAME pulse_hw_rom_tests COMMAND test_pulse_hw WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    endif()

    add_executable(test_pulse_params tests/test_pulse_params.cpp)
    target_include_directories(test_pulse_params PRIVATE src)
    target_compile_definitions(test_pulse_params PRIVATE PULSE_PRESETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/presets")
    if(NOT MSVC)
        target_compile_options(test_pulse_params PRIVATE -Wall -Wextra -Wshadow)
    endif()
    add_test(NAME pulse_params_tests COMMAND test_pulse_params)

    add_executable(test_pulse_rack tests/test_pulse_rack.cpp)
    target_include_directories(test_pulse_rack PRIVATE src)
    target_link_libraries(test_pulse_rack PRIVATE pulse_core)
    if(NOT MSVC)
        target_compile_options(test_pulse_rack PRIVATE -Wall -Wextra -Wshadow)
    endif()
    add_test(NAME pulse_rack_tests COMMAND test_pulse_rack WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
endif()

option(PULSE_BUILD_PLUGIN "Build JUCE VST3 / Standalone plugin" ON)
if(PULSE_BUILD_PLUGIN)
    set(PULSE_JUCE_DIR "" CACHE PATH "Path to local JUCE 8 checkout (empty: fetch from GitHub)")
    if(PULSE_JUCE_DIR)
        add_subdirectory(${PULSE_JUCE_DIR} juce)
    else()
        include(FetchContent)
        FetchContent_Declare(juce
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.9
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(juce)
    endif()

    set(PULSE_FORMATS "" CACHE STRING "Plugin formats (default: VST3 Standalone; AU on macOS; LV2 on Linux)")
    if(PULSE_FORMATS)
        set(FORMATS ${PULSE_FORMATS})
    else()
        set(FORMATS VST3 Standalone)
        if(APPLE)
            list(APPEND FORMATS AU)
        elseif(UNIX)
            list(APPEND FORMATS LV2)
        endif()
    endif()

    juce_add_plugin(OpenAMPulse
        PRODUCT_NAME "OpenAM-Pulse"
        COMPANY_NAME "Alan Marcero"
        BUNDLE_ID "com.alanmarcero.openampulse"
        PLUGIN_MANUFACTURER_CODE Amrc
        PLUGIN_CODE Puls
        FORMATS ${FORMATS}
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Instrument Synth
        AU_MAIN_TYPE kAudioUnitType_MusicDevice
        LV2URI "https://github.com/alanmarcero/OpenAM-Pulse"
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
        MICROPHONE_PERMISSION_ENABLED FALSE)

    juce_add_binary_data(OpenAMPulsePresets
        SOURCES
            presets/Alan_M_Pulse_Bank_A.syx
            presets/Alan_M_Pulse_Bank_A_names.txt)
    set_target_properties(OpenAMPulsePresets PROPERTIES POSITION_INDEPENDENT_CODE ON)

    set(PULSE_PLUGIN_SOURCES
        src/PluginProcessor.cpp
        src/PluginEditor.cpp
        src/ui/PulsePanel.cpp
        src/ui/PulseEditorDeck.cpp)

    target_sources(OpenAMPulse PRIVATE ${PULSE_PLUGIN_SOURCES})
    target_include_directories(OpenAMPulse PRIVATE src)
    if(MSVC)
        target_compile_options(OpenAMPulse PRIVATE $<$<NOT:$<CONFIG:Debug>>:/O2>)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(OpenAMPulse PRIVATE $<$<NOT:$<CONFIG:Debug>>:/clang:-O3>)
        endif()
    endif()
    target_compile_definitions(OpenAMPulse PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0)
    add_library(pulse_opt_flags INTERFACE)
    if(MSVC)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(pulse_opt_flags INTERFACE $<$<NOT:$<CONFIG:Debug>>:/O2 /clang:-O3>)
        else()
            target_compile_options(pulse_opt_flags INTERFACE $<$<NOT:$<CONFIG:Debug>>:/O2>)
        endif()
    else()
        target_compile_options(pulse_opt_flags INTERFACE $<$<NOT:$<CONFIG:Debug>>:-O3>)
    endif()

    target_link_libraries(OpenAMPulse
        PRIVATE
            pulse_core
            OpenAMPulsePresets
            juce::juce_audio_utils
            juce::juce_gui_extra
        PUBLIC
            juce::juce_recommended_config_flags
            pulse_opt_flags)

    openam_configure_audio_drivers(OpenAMPulse)
    openam_attach_low_latency_standalone(OpenAMPulse "${CMAKE_CURRENT_SOURCE_DIR}/src/suite/LowLatencyStandaloneApp.cpp")
    openam_add_clap_target(OpenAMPulse "com.alanmarcero.openampulse" instrument synthesizer polyphonic stereo)
    openam_sign_macos_bundles(OpenAMPulse)

    option(PULSE_SNAPSHOT "Build headless UI screenshot and verification tool" ON)
    if(PULSE_SNAPSHOT)
        juce_add_console_app(OpenAmPulseShot PRODUCT_NAME "OpenAmPulseShot")
        target_sources(OpenAmPulseShot PRIVATE tools/snapshot.cpp ${PULSE_PLUGIN_SOURCES})
        target_include_directories(OpenAmPulseShot PRIVATE src)
        target_compile_definitions(OpenAmPulseShot PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_DISPLAY_SPLASH_SCREEN=0
            JUCE_REPORT_APP_USAGE=0
            JUCE_STANDALONE_APPLICATION=1
            JucePlugin_Build_Standalone=0
            JucePlugin_VersionString="${PULSE_VERSION}"
            JUCE_MODAL_LOOPS_PER_PERFORM=1
            JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(OpenAmPulseShot PRIVATE
            pulse_core
            OpenAMPulsePresets
            juce::juce_audio_utils
            juce::juce_gui_extra
            juce::juce_recommended_config_flags)
        if(MSVC)
            target_link_options(OpenAmPulseShot PRIVATE /STACK:16777216)
        endif()
        add_test(NAME pulse_ui_suite_checks COMMAND OpenAmPulseShot --verify-ui)
    endif()
endif()
