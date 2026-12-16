cmake_minimum_required(VERSION 3.22)

project(Tunerio VERSION 1.2.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

# JUCE lives outside the project when the project sits in an iCloud-synced
# folder - sync corrupts build trees, so nothing large stays here
set(TUNERIO_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/JUCE" CACHE PATH "Path to JUCE")

if(NOT EXISTS "${TUNERIO_JUCE_DIR}/CMakeLists.txt")
    set(TUNERIO_JUCE_DIR "$ENV{HOME}/Library/Caches/Tunerio/JUCE")
endif()

if(NOT EXISTS "${TUNERIO_JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE not found. Run ./update.sh, which fetches it.")
endif()

message(STATUS "Using JUCE from ${TUNERIO_JUCE_DIR}")
add_subdirectory("${TUNERIO_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")

juce_add_plugin(Tunerio
    COMPANY_NAME            "Tunerio"
    BUNDLE_ID               "com.tunerio.tunerio"
    PLUGIN_MANUFACTURER_CODE Tnro
    PLUGIN_CODE             Tnr1
    FORMATS                 VST3 AU Standalone
    PRODUCT_NAME            "Tunerio"
    IS_SYNTH                FALSE
    NEEDS_MIDI_INPUT        FALSE
    NEEDS_MIDI_OUTPUT       FALSE
    IS_MIDI_EFFECT          FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES         "Analyzer" "Tools"
    AU_MAIN_TYPE            kAudioUnitType_Effect)

target_sources(Tunerio PRIVATE
    Source/Analyzer.cpp
    Source/NnlsChroma.cpp
    Source/ArtPanel.cpp
    Source/DropZone.cpp
    Source/LiveListener.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# artwork shipped inside the plugin, used when the Application Support
# folder has no images in it
file(GLOB TUNERIO_ART "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Art/*.jpg"
                      "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Art/*.png")
juce_add_binary_data(TunerioArt SOURCES ${TUNERIO_ART})

target_compile_definitions(Tunerio PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_link_libraries(Tunerio
    PRIVATE
        TunerioArt
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Small console harness so the detection can be checked outside a DAW:
#   ./build/TunerioTest_artefacts/Release/TunerioTest file1.wav file2.wav
# ---------------------------------------------------------------------------
juce_add_console_app(TunerioTest PRODUCT_NAME "TunerioTest")

target_sources(TunerioTest PRIVATE Source/Analyzer.cpp Source/NnlsChroma.cpp Tools/TestMain.cpp)

target_compile_definitions(TunerioTest PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1)

target_include_directories(TunerioTest PRIVATE Source)

target_link_libraries(TunerioTest
    PRIVATE juce::juce_audio_formats juce::juce_dsp
    PUBLIC  juce::juce_recommended_config_flags)

# ---------------------------------------------------------------------------
# Offscreen render of the editor, for checking layout without a host
# ---------------------------------------------------------------------------
juce_add_console_app(TunerioRender PRODUCT_NAME "TunerioRender")

target_sources(TunerioRender PRIVATE
    Source/Analyzer.cpp
    Source/NnlsChroma.cpp
    Source/ArtPanel.cpp
    Source/DropZone.cpp
    Source/LiveListener.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Tools/RenderUI.cpp)

target_compile_definitions(TunerioRender PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="Tunerio"
    JucePlugin_VersionString="${PROJECT_VERSION}"
    JucePlugin_IsSynth=0
    JucePlugin_WantsMidiInput=0
    JucePlugin_ProducesMidiOutput=0)

target_include_directories(TunerioRender PRIVATE Source)

target_link_libraries(TunerioRender
    PRIVATE TunerioArt juce::juce_audio_utils juce::juce_dsp
    PUBLIC  juce::juce_recommended_config_flags)

# ---------------------------------------------------------------------------
# Streams a file through the plugin to exercise live listening
# ---------------------------------------------------------------------------
juce_add_console_app(TunerioCycleTest PRODUCT_NAME "TunerioCycleTest")

target_sources(TunerioCycleTest PRIVATE
    Source/Analyzer.cpp Source/NnlsChroma.cpp Source/ArtPanel.cpp Source/DropZone.cpp
    Source/LiveListener.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp
    Tools/CycleTest.cpp)

target_compile_definitions(TunerioCycleTest PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="Tunerio" JucePlugin_VersionString="${PROJECT_VERSION}"
    JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0 JucePlugin_ProducesMidiOutput=0)

target_include_directories(TunerioCycleTest PRIVATE Source)

target_link_libraries(TunerioCycleTest
    PRIVATE TunerioArt juce::juce_audio_utils juce::juce_dsp
    PUBLIC  juce::juce_recommended_config_flags)

juce_add_console_app(TunerioLiveTest PRODUCT_NAME "TunerioLiveTest")

target_sources(TunerioLiveTest PRIVATE
    Source/Analyzer.cpp
    Source/NnlsChroma.cpp
    Source/ArtPanel.cpp
    Source/DropZone.cpp
    Source/LiveListener.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Tools/LiveTest.cpp)

target_compile_definitions(TunerioLiveTest PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="Tunerio"
    JucePlugin_VersionString="${PROJECT_VERSION}"
    JucePlugin_IsSynth=0
    JucePlugin_WantsMidiInput=0
    JucePlugin_ProducesMidiOutput=0)

target_include_directories(TunerioLiveTest PRIVATE Source)

target_link_libraries(TunerioLiveTest
    PRIVATE TunerioArt juce::juce_audio_utils juce::juce_dsp
    PUBLIC  juce::juce_recommended_config_flags)
