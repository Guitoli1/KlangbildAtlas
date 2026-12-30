cmake_minimum_required(VERSION 3.22)

project(KlangbildAtlas VERSION 1.5.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: liegt der Ordner "JUCE" neben dieser Datei, wird er benutzt,
# sonst wird JUCE automatisch von GitHub geladen.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

set(KB_FORMATS VST3 Standalone)
if(APPLE)
    set(KB_FORMATS AU VST3 Standalone)
endif()

juce_add_plugin(KlangbildAtlas
    COMPANY_NAME "Klangbild"
    BUNDLE_ID "de.klangbild.atlas"
    PLUGIN_MANUFACTURER_CODE Klbd
    PLUGIN_CODE Kbat
    FORMATS ${KB_FORMATS}
    PRODUCT_NAME "Klangbild Atlas"
    PLUGIN_NAME "KB Atlas"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(AtlasAssets SOURCES
    Resources/Yellowtail-Regular.ttf
    Resources/Oswald-Medium.ttf
    Resources/Oswald-Regular.ttf)

target_sources(KlangbildAtlas PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Display.cpp
    Source/MicView.cpp
    Source/BoxEar.cpp
    Source/SwapPanel.cpp
    Source/Tidy.cpp
    Source/VintageUI.cpp)

target_include_directories(KlangbildAtlas PRIVATE Source)

target_compile_definitions(KlangbildAtlas PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(KlangbildAtlas
    PRIVATE
        AtlasAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)


# Selbsttest (nur auf Wunsch): cmake -DKB_TESTS=ON, dann das Programm AtlasTest starten
option(KB_TESTS "Selbsttest bauen" OFF)
if(KB_TESTS)
    target_compile_definitions(KlangbildAtlas PUBLIC JUCE_MODAL_LOOPS_PERMITTED=1)
    juce_add_console_app(AtlasTest PRODUCT_NAME "AtlasTest")
    target_sources(AtlasTest PRIVATE Tests/AtlasTest.cpp)
    target_include_directories(AtlasTest PRIVATE Source $<TARGET_PROPERTY:KlangbildAtlas,INCLUDE_DIRECTORIES>)
    target_compile_definitions(AtlasTest PRIVATE $<TARGET_PROPERTY:KlangbildAtlas,COMPILE_DEFINITIONS>)
    target_link_libraries(AtlasTest PRIVATE KlangbildAtlas AtlasAssets)
endif()
