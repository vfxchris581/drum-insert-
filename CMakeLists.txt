cmake_minimum_required(VERSION 3.22)

project(DrumInsert VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary" FORCE)
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(DRUM_INSERT_BUILD_TESTS "Build the test suite and the test instrument" ON)

include(cmake/Dependencies.cmake)

# ---------------------------------------------------------------------------------------------
# Sources shared by the plugin and the test runner (everything except plugin-client glue)
set(DRUM_INSERT_CORE_SOURCES
    src/core/Pattern.cpp
    src/core/MidiScheduler.cpp
    src/core/MidiFileImport.cpp
    src/core/DrumMap.cpp
    src/core/DrumDocument.cpp
    src/core/InstrumentMap.cpp
    src/core/KitLayouts.cpp
    src/core/Humanizer.cpp
    src/core/MidiExport.cpp
    src/library/Library.cpp
    src/editor/EditorModel.cpp
    src/generator/GrooveGenerator.cpp
    src/generator/GeneratorController.cpp
    src/generator/FillGenerator.cpp
    src/host/InstrumentRecognizer.cpp
    src/host/PluginScanManager.cpp
    src/host/InstrumentSlot.cpp
    src/host/InstrumentRack.cpp
    src/plugin/PluginProcessor.cpp
    src/plugin/HumanizeParameters.cpp
    src/plugin/Diagnostics.cpp
    src/plugin/PluginEditor.cpp
    src/ui/SlotStrip.cpp
    src/ui/MidiOutStrip.cpp
    src/ui/DrumGridComponent.cpp
    src/ui/DrumEditorPanel.cpp
    src/ui/GeneratorPanel.cpp
    src/ui/FillPanel.cpp
    src/ui/PerformancePanel.cpp
    src/ui/LibraryPanel.cpp
    src/ui/PluginWindowManager.cpp
    src/ui/LookAndFeel.cpp)

set(DRUM_INSERT_COMPILE_DEFINITIONS
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=0
    JUCE_PLUGINHOST_LADSPA=0
    JUCE_PLUGINHOST_LV2=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    DRUM_INSERT_VERSION_STRING="${PROJECT_VERSION}")

set(DRUM_INSERT_JUCE_MODULES
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_gui_extra
    juce::juce_dsp)

# Audio Unit hosting (macOS). PLUGINHOST_AU makes JUCE define JUCE_PLUGINHOST_AU=1 and link
# CoreAudioKit/AudioUnit for every target that hosts plugins.

# ---------------------------------------------------------------------------------------------
# Out-of-process plugin scanner, shipped inside the plugin bundle
juce_add_gui_app(DrumInsertScanner
    PRODUCT_NAME "DrumInsertScanner"
    COMPANY_NAME "vfxchris581"
    BUNDLE_ID "com.vfxchris581.druminsert.scanner"
    PLUGINHOST_AU TRUE
    PLIST_TO_MERGE "<plist><dict><key>LSUIElement</key><true/></dict></plist>")
target_sources(DrumInsertScanner PRIVATE scanner/ScannerMain.cpp)
target_compile_definitions(DrumInsertScanner PRIVATE ${DRUM_INSERT_COMPILE_DEFINITIONS}
    JUCE_APPLICATION_NAME_STRING="DrumInsertScanner"
    JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
target_link_libraries(DrumInsertScanner PRIVATE
    juce::juce_audio_processors
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------------------------
# The plugin
juce_add_plugin(DrumInsert
    PRODUCT_NAME "Drum Insert"
    COMPANY_NAME "vfxchris581"
    BUNDLE_ID "com.vfxchris581.druminsert"
    PLUGIN_MANUFACTURER_CODE Vfxc
    PLUGIN_CODE DrIn
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Drum
    PLUGINHOST_AU TRUE
    FORMATS VST3)

target_sources(DrumInsert PRIVATE ${DRUM_INSERT_CORE_SOURCES})
target_include_directories(DrumInsert PRIVATE src)
target_compile_definitions(DrumInsert PUBLIC ${DRUM_INSERT_COMPILE_DEFINITIONS})
target_link_libraries(DrumInsert
    PRIVATE ${DRUM_INSERT_JUCE_MODULES}
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_lto_flags
           juce::juce_recommended_warning_flags)

# Put the scanner inside the VST3 bundle: <bundle>/Contents/Resources/
add_dependencies(DrumInsert_VST3 DrumInsertScanner)
set(_vst3_bundle "$<GENEX_EVAL:$<TARGET_PROPERTY:DrumInsert_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
if(APPLE)
    add_custom_command(TARGET DrumInsert_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_vst3_bundle}/Contents/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:DrumInsertScanner>"
                "${_vst3_bundle}/Contents/Resources/DrumInsertScanner.app"
        COMMAND codesign --force --deep --sign - "${_vst3_bundle}"
        VERBATIM)
else()
    add_custom_command(TARGET DrumInsert_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_vst3_bundle}/Contents/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:DrumInsertScanner>"
                "${_vst3_bundle}/Contents/Resources/"
        VERBATIM)
endif()

if(DRUM_INSERT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
