cmake_minimum_required(VERSION 3.22)
project(Pictosynth VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

# ------------------------------------------------------------- options ----
option(PICTOSYNTH_CLAP  "Build the CLAP plug-in (via clap-juce-extensions)" ON)
option(PICTOSYNTH_LV2   "Build the LV2 plug-in" ON)
option(PICTOSYNTH_AAX   "Build the AAX plug-in (Windows/macOS; Pro Tools needs PACE signing for release builds)" ON)
option(PICTOSYNTH_ASIO  "Enable ASIO devices in the Windows standalone app" ON)
option(PICTOSYNTH_JACK  "Enable JACK devices in the Linux standalone app" ON)
option(PICTOSYNTH_UNITY "Build the Unity game-engine plug-in (experimental)" OFF)
set(PICTOSYNTH_JUCE_TAG "9.0.7" CACHE STRING "JUCE version to download when ext/JUCE is absent")

# ---------------------------------------------------------------- JUCE ----
include(FetchContent)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ext/JUCE/CMakeLists.txt")
    add_subdirectory(ext/JUCE)
else()
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                              GIT_TAG ${PICTOSYNTH_JUCE_TAG} GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ------------------------------------------------------- core (no JUCE) ----
add_library(pictosynth_core STATIC
    src/core/Tuning.cpp
    src/core/Canvas.cpp
    src/core/Wavetable.cpp
    src/core/Instrument.cpp
    src/core/ImageSynth.cpp
    src/core/Analyzer.cpp
    src/core/Processes.cpp
    src/core/Painter.cpp
    src/core/ImageFilter.cpp)
target_include_directories(pictosynth_core PUBLIC src/core)
set_target_properties(pictosynth_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_definitions(pictosynth_core PUBLIC _USE_MATH_DEFINES)
    target_compile_options(pictosynth_core PRIVATE /W3)
else()
    target_compile_options(pictosynth_core PRIVATE -Wall -Wextra)
endif()

add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE pictosynth_core)
enable_testing()
add_test(NAME core_tests COMMAND core_tests)

# ------------------------------------------------------------- formats ----
set(PICTOSYNTH_FORMATS Standalone VST3)
if(PICTOSYNTH_LV2)
    list(APPEND PICTOSYNTH_FORMATS LV2)
endif()
if(APPLE)
    list(APPEND PICTOSYNTH_FORMATS AU)
    if(CMAKE_GENERATOR STREQUAL "Xcode")
        list(APPEND PICTOSYNTH_FORMATS AUv3)   # app extensions need the Xcode generator
    endif()
endif()
if((WIN32 OR APPLE) AND PICTOSYNTH_AAX)
    list(APPEND PICTOSYNTH_FORMATS AAX)
endif()
if(PICTOSYNTH_UNITY)
    list(APPEND PICTOSYNTH_FORMATS Unity)
endif()
message(STATUS "Pictosynth formats: ${PICTOSYNTH_FORMATS}")

juce_add_plugin(Pictosynth
    PRODUCT_NAME "Pictosynth"
    COMPANY_NAME "Pictosynth"
    COMPANY_WEBSITE "https://github.com/78Hz/pictosynth"
    BUNDLE_ID "org.pictosynth.pictosynth"
    PLUGIN_MANUFACTURER_CODE Pxsy
    PLUGIN_CODE Pxs1
    DESCRIPTION "Image-to-sound synthesizer: paint sound"
    FORMATS ${PICTOSYNTH_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth Generator
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    AAX_CATEGORY AAX_ePlugInCategory_SWGenerators
    LV2URI "https://pictosynth.org/plugins/pictosynth"
    MICROPHONE_PERMISSION_ENABLED FALSE)

juce_generate_juce_header(Pictosynth)

target_sources(Pictosynth PRIVATE
    src/app/PluginProcessor.cpp
    src/app/Document.cpp
    src/app/CanvasView.cpp
    src/app/Panels.cpp
    src/app/InstrumentPanel.cpp
    src/app/DisplacementPanel.cpp
    src/app/PresetLibrary.cpp
    src/app/MainComponent.cpp
    src/app/StandaloneApp.cpp
    src/app/SelfTest.cpp)

set(PICTOSYNTH_ASIO_VALUE 0)
if(WIN32 AND PICTOSYNTH_ASIO)
    set(PICTOSYNTH_ASIO_VALUE 1)    # JUCE 9 bundles the ASIO headers (Steinberg ASIO SDK, GPLv3 / proprietary)
endif()
set(PICTOSYNTH_JACK_VALUE 0)
if(UNIX AND NOT APPLE AND PICTOSYNTH_JACK)
    set(PICTOSYNTH_JACK_VALUE 1)
endif()

target_compile_definitions(Pictosynth
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
        JUCE_ASIO=${PICTOSYNTH_ASIO_VALUE}
        JUCE_JACK=${PICTOSYNTH_JACK_VALUE}
        JUCE_ALSA=1
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=1)

target_link_libraries(Pictosynth
    PRIVATE
        pictosynth_core
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_audio_devices
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ----------------------------------------------------------------- CLAP ----
if(PICTOSYNTH_CLAP)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ext/clap-juce-extensions/CMakeLists.txt")
        add_subdirectory(ext/clap-juce-extensions EXCLUDE_FROM_ALL)
    else()
        FetchContent_Declare(clap_juce_extensions
            GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
            GIT_TAG main
            GIT_SHALLOW TRUE
            GIT_SUBMODULES_RECURSE TRUE)
        FetchContent_GetProperties(clap_juce_extensions)
        if(NOT clap_juce_extensions_POPULATED)
            FetchContent_Populate(clap_juce_extensions)
            add_subdirectory(${clap_juce_extensions_SOURCE_DIR} ${clap_juce_extensions_BINARY_DIR} EXCLUDE_FROM_ALL)
        endif()
    endif()
    clap_juce_extensions_plugin(TARGET Pictosynth
        CLAP_ID "org.pictosynth.pictosynth"
        CLAP_FEATURES instrument synthesizer stereo)
endif()

# ---------------------------------------------------------- host tests ----
# Small hosts that load the built plug-ins like a DAW does (used in CI).
option(PICTOSYNTH_HOST_TESTS "Build the plug-in host tests" ON)
if(PICTOSYNTH_HOST_TESTS)
    juce_add_console_app(pictosynth_host_test PRODUCT_NAME "pictosynth_host_test")
    target_sources(pictosynth_host_test PRIVATE tools/host_test/PluginHostTest.cpp)
    juce_generate_juce_header(pictosynth_host_test)
    target_compile_definitions(pictosynth_host_test PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_LV2=1 JUCE_PLUGINHOST_AU=1
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_JACK=0)
    target_link_libraries(pictosynth_host_test PRIVATE
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_dsp juce::juce_gui_extra
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

    if(PICTOSYNTH_CLAP)
        add_executable(pictosynth_clap_test tools/host_test/ClapHostTest.cpp)
        target_link_libraries(pictosynth_clap_test PRIVATE clap ${CMAKE_DL_LIBS})
        if(MSVC)
            target_compile_definitions(pictosynth_clap_test PRIVATE _USE_MATH_DEFINES)
        endif()
    endif()
endif()
