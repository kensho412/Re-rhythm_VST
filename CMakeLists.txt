cmake_minimum_required(VERSION 3.22)

option(TRI_UNIVERSAL "Build universal (arm64 + x86_64) binaries" OFF)
if(TRI_UNIVERSAL)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(TriSystemVST VERSION 0.4.3 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)

add_subdirectory(JUCE)

file(GLOB TERRAIN_IMAGES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/terrain/*.jpg)
juce_add_binary_data(TriTerrainData SOURCES ${TERRAIN_IMAGES})

set(TRI_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/TerrainBank.cpp
    Source/TerrainView.cpp)

function(tri_configure target)
    target_sources(${target} PRIVATE ${TRI_SOURCES})
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1)   # repaint only the dirty rects (Metal layer)
    target_link_libraries(${target}
        PRIVATE
            TriTerrainData
            juce::juce_audio_utils
            juce::juce_opengl
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags)
endfunction()

# VST3 / AU instrument with MIDI output (Ableton, Studio One, Cubase, Reaper, Bitwig ...)
# + Standalone for testing.
juce_add_plugin(TriSystem
    COMPANY_NAME "TriSystem"
    BUNDLE_ID "com.trisystem.rerhythm"
    PLUGIN_MANUFACTURER_CODE Trsy
    PLUGIN_CODE Tri1
    FORMATS VST3 AU Standalone
    PLUGIN_NAME "Re:rhythm"
    PRODUCT_NAME "Re-rhythm"          # file name (":" is not allowed in file names)
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Generator
    COPY_PLUGIN_AFTER_BUILD FALSE)
tri_configure(TriSystem)

# AU MIDI FX ("aumi") for Logic Pro's MIDI FX slot.
juce_add_plugin(TriSystemMidiFX
    COMPANY_NAME "TriSystem"
    BUNDLE_ID "com.trisystem.rerhythm.midifx"
    PLUGIN_MANUFACTURER_CODE Trsy
    PLUGIN_CODE Tri2
    FORMATS AU
    PLUGIN_NAME "Re:rhythm MIDI FX"
    PRODUCT_NAME "Re-rhythm MIDI FX"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)
tri_configure(TriSystemMidiFX)

# Headless test of the ported physics/orbit engine.
add_executable(TriEngineTest Tests/EngineTest.cpp)
target_include_directories(TriEngineTest PRIVATE Source)

# Headless check of the ball-position -> rhythm mapping (Jacoby et al. 2024 rhythm triangle).
add_executable(TriMappingTest Tests/MappingTest.cpp)
target_include_directories(TriMappingTest PRIVATE Source)

# Headless MIDI timing test: runs the real processor against a fake DAW play head.
juce_add_console_app(TriMidiTest PRODUCT_NAME "TriMidiTest")
target_sources(TriMidiTest PRIVATE Tests/MidiTest.cpp ${TRI_SOURCES})
target_compile_definitions(TriMidiTest PRIVATE
    JucePlugin_Name="TriSystem" JucePlugin_IsMidiEffect=0
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(TriMidiTest PRIVATE TriTerrainData juce::juce_audio_utils juce::juce_opengl
    juce::juce_recommended_config_flags)

# Headless terrain-selection test: per-group switches, equal-weight mixing, v0.3 state migration.
juce_add_console_app(TriMixTest PRODUCT_NAME "TriMixTest")
target_sources(TriMixTest PRIVATE Tests/MixTest.cpp ${TRI_SOURCES})
target_compile_definitions(TriMixTest PRIVATE
    JucePlugin_Name="TriSystem" JucePlugin_IsMidiEffect=0
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(TriMixTest PRIVATE TriTerrainData juce::juce_audio_utils juce::juce_opengl
    juce::juce_recommended_config_flags)

# Off-screen PNG of the editor (map picker check without a DAW).
juce_add_console_app(TriEditorSnapshot PRODUCT_NAME "TriEditorSnapshot")
target_sources(TriEditorSnapshot PRIVATE Tests/EditorSnapshot.cpp ${TRI_SOURCES})
target_compile_definitions(TriEditorSnapshot PRIVATE
    JucePlugin_Name="TriSystem" JucePlugin_IsMidiEffect=0
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(TriEditorSnapshot PRIVATE TriTerrainData juce::juce_audio_utils juce::juce_opengl
    juce::juce_recommended_config_flags)

# Records ball trajectory, position-specified interval shares and emitted note-ons (paper figure).
juce_add_console_app(TriTrajectoryLog PRODUCT_NAME "TriTrajectoryLog")
target_sources(TriTrajectoryLog PRIVATE Tests/TrajectoryLog.cpp ${TRI_SOURCES})
target_compile_definitions(TriTrajectoryLog PRIVATE
    JucePlugin_Name="TriSystem" JucePlugin_IsMidiEffect=0
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(TriTrajectoryLog PRIVATE TriTerrainData juce::juce_audio_utils juce::juce_opengl
    juce::juce_recommended_config_flags)
